# 006-05-1's rows: 006-04-3's (rows_006_04_3.py, its chain before it), then 05-1's own: the generator's drawn constants
# (plans/006-abstraction 05 R4, R12, R14), its pairs and orders, the checker's fixes from AQ533 on, and the
# sanitize preset's moving storage and poisoned memory (AQ561, AQ586).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_04_3.py"), encoding="utf-8").read(), globals())

DRAWN = 'tests/generator/generator.cpp'

# ---- the drawn constants (R4, R12, R14), by the generator suite's own cases ----
row("HC1 a held constant's float compared by `==`, a NaN no value of its own (R4)", DRAWN,
    'const char *bits = type.leaf->bits;', 'const char *bits = nullptr;', suite_name='generator')
row("HC4 a held map's order not compared (R12)", DRAWN,
    'keys_b := b.keys()\\n    values_a := a.values()\\n    values_b := b.values()', 'keys_b := a.keys()\\n    values_a := a.values()\\n    values_b := a.values()', suite_name='generator')
row("HC5 an enum's payload-less case always its first (R14, AQ519)", DRAWN,
    '                    type.empty_last = _below(state, 2) == 0;\n', '                    type.empty_last = _below(state, 2) == 0 && false;\n', suite_name='generator')
row("HC6 no drawn constant of a generic's instance (R14)", DRAWN,
    '                    type.generic = _has(state, FEATURE_GENERICS) && _below(state, 2) == 0;\n',
    '                    type.generic = _has(state, FEATURE_GENERICS) && _below(state, 2) == 0 && false;\n', suite_name='generator')
row("HC2 a work shape's bound raised past what the step limit leaves (R4)", DRAWN,
    'constexpr uint32_t _WORK_PIECES = 32;', 'constexpr uint32_t _WORK_PIECES = 4096;', suite_name='generator')
row("HC3 no drawn function's struct holding a float run as a constant (R4)", DRAWN,
    'return kind && _callable_in_expression(state, function, result) && (_is_structure(result) || _compares_exactly(state, result) || _is_float(result));',
    'return kind && _callable_in_expression(state, function, result) && (_compares_exactly(state, result) || _is_float(result));', suite_name='generator')

# ---- a grouped result's parentheses (AQ533) and a public face's private types (AQ534) ----
DECLARATIONS = 'pyco-script/src/semantic/declarations.cpp'
row("GRD1 a result grouped before an `or` told to drop its parentheses (AQ533)", 'pyco-script/src/syntax/parser.cpp',
    'bool grouped = one && joined && _kind_of(', 'bool grouped = false && one && joined && _kind_of(', suite_name='spec')
row("GRD2 any one type before an `or` let keep its parentheses (AQ533)", 'pyco-script/src/syntax/parser.cpp',
    'bool grouped = one && joined && _kind_of(parser, parser->pending.data[mark]) == node_kind_t::result_type;', 'bool grouped = one && joined;', suite_name='syntax')
row("EU15 a private enum in a public face", DECLARATIONS,
    'row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::interface_type ||',
    'row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::interface_type ||', rewritten=True)
row("PVF1 a private alias in a public face passed over (AQ534, _private_definition)", DECLARATIONS,
    'row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::generic_type;', 'row.kind == symbol_kind_t::generic_type;')
row("PVF2 a private generic type in a public face passed over (AQ534, _private_definition)", DECLARATIONS,
    'row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::generic_type;', 'row.kind == symbol_kind_t::alias;')
row("PVF3 a map's value passed over in a public face (AQ534, _private_written)", DECLARATIONS,
    'return key._value != 0 ? key : _private_written(checker, context, syntax::map_type_part(context.tree, node, 1));', 'return key;')
row("PVF4 only a written type's first part looked at (AQ534, _private_written)", DECLARATIONS,
    'for (uint32_t index = first; index < syntax::child_count(context.tree, node) && found._value == 0; index++)\n            {\n                found = _private_written(',
    'for (uint32_t index = first; index < syntax::child_count(context.tree, node) && index == first; index++)\n            {\n                found = _private_written(')
row("PVF5 an instance's arguments passed over in a constant's type (AQ534, _private_in_row)", DECLARATIONS,
    'return generic._value != 0 ? generic : _private_among(', 'return generic._value != 0 || !checker->refused ? generic : _private_among(')
row("PVF6 a result's error passed over in a constant's type (AQ534, _private_in_row)", DECLARATIONS,
    '                return _private_among(checker, row, 0, row.count, 1);\n', '                return _private_among(checker, row, 0, row.kind == type_kind_t::result ? 1 : row.count, 1);\n')

# ---- two gaps in the walks over a type's parts, found by reading them for AQ532 ----
row("SVR1 a generic's several results bind nothing (_match)", 'pyco-script/src/semantic/generics.cpp',
    'bool as_many = result_count(types, pattern) == result_count(types, actual);', 'bool as_many = result_count(types, pattern) == 0;')
row("SVR2 a generic's several results matched by the first alone (_match)", 'pyco-script/src/semantic/generics.cpp',
    'for (uint32_t index = 0; index < result_count(types, pattern) && as_many && agrees; index++)',
    'for (uint32_t index = 0; index < 1 && as_many && agrees; index++)')

# ---- AQ537: no fix writes `T or E` in an expression, where `or` is an operator (grammar.md) ----
row("NFR1 E0205's and E0211's fixes writing a result's type (_written_as_type_alone)", 'pyco-script/src/semantic/constants.cpp',
    'if (_kind(context, type_node) != syntax::node_kind_t::result_type)', 'if (_kind(context, type_node) != syntax::node_kind_t::result_type || checker != nullptr)')
row("NFR2 E0802's fallback a result's default (_valued)", 'pyco-script/src/semantic/expressions.cpp',
    'if (kind_of(types, value) == type_kind_t::results || is_result(types, value))', 'if (kind_of(types, value) == type_kind_t::results)')
row("NFR3 E0905's assignment reading a result's default (_compound_on_map)", 'pyco-script/src/semantic/bodies.cpp',
    'if (is_result(types, type))\n            {\n                return; // no expression', 'if (is_result(types, type) && false)\n            {\n                return; // no expression')
row("NFR4 E0704's arm giving a result's default (_append_type)", 'pyco-script/src/semantic/patterns.cpp',
    '!is_result(types, type); // a result', '!same(type, TYPE_ERROR); // a result')
row("NFR5 a built-in method's result named without a result's parentheses (_append_part)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'return core::append(out, core::text("?")) && append_operand_name(out, types, parts.element);',
    'return core::append(out, core::text("?")) && append_type_name(out, types, parts.element);')

# ---- AQ539: `a or b` in an expression is E0313 when a side names a value (grammar.md) ----
row("ORV1 values joined by `or` read as a result type (_joins_values)", 'pyco-script/src/semantic/declarations.cpp',
    'values = values || (_side_declared(checker, context, side) && !_denotes_type(checker, context, side));',
    'values = values || (_side_declared(checker, context, side) && !_denotes_type(checker, context, side) && false);')
row("ORV2 an undeclared name taken for a value (_joins_values)", 'pyco-script/src/semantic/declarations.cpp',
    'values = values || (_side_declared(checker, context, side) && !_denotes_type(checker, context, side));',
    'values = values || !_denotes_type(checker, context, side);')
row("ORV3 an undeclared name beside a value left unreported (_or_of_values)", 'pyco-script/src/semantic/expressions.cpp',
    'if (_side_declared(checker, context, side))\n                {\n                    continue;',
    'if (_side_declared(checker, context, side) || true)\n                {\n                    continue;')
row("ORV4 a map's entry of values read as a map type (_resolve_type)", 'pyco-script/src/semantic/expressions.cpp',
    '_or_of_values(checker, context, value);\n                    break;', '_or_of_values(checker, context, value);')
row("ORV5 a definition of `a or b` or `[a: b]` classified by its form alone (_class_of_sides)", 'pyco-script/src/semantic/declarations.cpp',
    'if (found == _definition_class_t::constant)\n                {\n                    *next = {0};',
    'if (found == _definition_class_t::constant && false)\n                {\n                    *next = {0};')
row("ORV6 a definition of `a or b` named before its sides are known (_classify)", 'pyco-script/src/semantic/declarations.cpp',
    'if (_kind(context, _right_of(checker, row)) != syntax::node_kind_t::result_type)\n                {\n                    _check_name(',
    'if (_kind(context, _right_of(checker, row)) != syntax::node_kind_t::none)\n                {\n                    _check_name(')
row("DF9 E0607's fix before a header's brace without its parentheses (AQ541, _default_value_fix)", 'pyco-script/src/semantic/expressions.cpp',
    'bool header = after < tokens->count &&', 'bool header = false && after < tokens->count &&')

# AQ540: a type instance's defaults and cases' values made by need, nodes of the module's walk.
row("NDF1 an instance's defaults made at its completion, whatever needs them (AQ540, _drain_completions)", 'pyco-script/src/semantic/generics.cpp',
    'if (checker->cases_resolved)\n                    {\n                        _instance_defaults(checker, made);', 'if (checker->cases_resolved || made._value != 0)\n                    {\n                        _instance_defaults(checker, made);')
row("NDF2 a default through an instance its type's syntax can't name read before it is made (AQ540, _check_default)", 'pyco-script/src/semantic/constants.cpp',
    'value = _default_needed(checker, row.type) ? _default_value(checker, row.type) : value_t{0};', 'value = _default_value(checker, row.type);')
row("NDF3 a generic's own default checked in the instance's scope that needed it first (AQ540, _check_node)", 'pyco-script/src/semantic/constants.cpp',
    '(_row(checker, record).flags & SYMBOL_INSTANCE) && !own_code;', '(_row(checker, record).flags & SYMBOL_INSTANCE) && (own_code || record._value != 0);')
row("NDF4 no sweep of the instances nothing needed (AQ540, _declare)", 'pyco-script/src/semantic/declarations.cpp',
    '            _instances_defaulted(checker);\n', '            if (checker->refused)\n            {\n                _instances_defaulted(checker);\n            }\n')
row("NDF5 an instance's written default gathered as its own, not its generic's (AQ540, _visit)", 'pyco-script/src/semantic/constants.cpp',
    "                if (value != 0 && own._value != 0 && own._value != constant._value)\n                {\n                    _push_dependency(checker, own); // an instance's: its generic's own, copied (R3)",
    "                if (value != 0 && own._value != 0 && own._value != constant._value)\n                {\n                    _gather(checker, context, value);")
row("EVW2 a generic enum's payload-less case copied of the generic's own type (AQ519, _copied_value)", 'pyco-script/src/semantic/constants.cpp',
    '                value = _payload_case_value(checker, made);\n', '                value = given.value;\n', suite_name='semantic', rewritten=True)
# Restated for AQ533's, AQ539's and AQ540's code.
row("RE4 several results' `or` not read", 'pyco-script/src/syntax/parser.cpp',
    '            if (!joined)\n            {\n                return _list(parser, node_kind_t::results, mark,', '            if (true)\n            {\n                return _list(parser, node_kind_t::results, mark,', suite_name="syntax", rewritten=True)
row("RE15 a result type on a definition's right side a constant", 'pyco-script/src/semantic/declarations.cpp',
    'return _class_of_sides(checker, context, syntax::child(context.tree, right, 0), syntax::child(context.tree, right, 1), _definition_class_t::alias, next);', 'return _definition_class_t::constant;', suite_name="semantic", rewritten=True)
row("B92 a return out of a deferred block held to its results (AK1)", 'pyco-script/src/semantic/bodies.cpp',
    'code_t::e0416, keyword, _text(checker, keyword));\n                _unwanted(checker, context, node, TYPE_NONE);\n                return;\n', 'code_t::e0416, keyword, _text(checker, keyword));\n', rewritten=True)
row("RE13 a result in error counted against a return", 'pyco-script/src/semantic/bodies.cpp',
    '            if (same(result, TYPE_ERROR))\n            {\n                _unwanted(checker, context, node, TYPE_ERROR);\n                return;\n            }\n', '', rewritten=True)
row("FX31 a fixed array adding no depth by its shape (R34's assert)", 'pyco-script/src/semantic/declarations.cpp',
    'syntax::child(context.tree, item.node, 1), .added = item.added + 1, .generic', 'syntax::child(context.tree, item.node, 1), .added = item.added, .generic', rewritten=True)
row("TR1 the shape walk opens a dynamic array's element by value, a cycle through an array E0603 again (R25)", 'pyco-script/src/semantic/declarations.cpp',
    "// it holds, which is walked on its own records' turns.\n                    _shape_leaf(item, item.added + 1, leaf);",
    "// it holds, which is walked on its own records' turns.\n                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 0), .added = item.added + 1, .generic = item.generic, .judged = item.judged});", rewritten=True)
row("TR2 a dynamic array counted as no level of depth, E9918 a level late (R25)", 'pyco-script/src/semantic/declarations.cpp',
    "// it holds, which is walked on its own records' turns.\n                    _shape_leaf(item, item.added + 1, leaf);",
    "// it holds, which is walked on its own records' turns.\n                    _shape_leaf(item, item.added, leaf);", rewritten=True)
row("GY14 an instance's written default checked again, not its generic's copied", 'pyco-script/src/semantic/constants.cpp',
    'if (node != 0 && own._value != 0 && own._value != field._value)', 'if (node != 0 && own._value != 0 && own._value != field._value && false)', rewritten=True)
row("GY6 a generic's own instance no node of the walks by shape (a generic holding itself)", 'pyco-script/src/semantic/declarations.cpp',
    'if (_is_copy(checker, index))\n            {\n                return false;', 'if ((row.flags & SYMBOL_INSTANCE) != 0)\n            {\n                return false;', rewritten=True)
row("LN1 a length that calls folded in place, not a node of the walk", 'pyco-script/src/semantic/declarations.cpp',
    'bool calls = _holds_call(context, length_node);', 'bool calls = _holds_call(context, length_node) && false;', suite_name='semantic', rewritten=True)
row("LN3 a length's call of no integer type unreported", 'pyco-script/src/semantic/declarations.cpp',
    'if (!integer)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0913, _range(context, length_node)); // valued or not (AQ542)',
    'if (!integer && !calls)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0913, _range(context, length_node)); // valued or not (AQ542)', suite_name='semantic', rewritten=True)
row("NDF7 a watched expression's name lost to a length inside it (AQ542, _length_operand)", 'pyco-script/src/semantic/constants.cpp',
    '            checker->parameters_watched = watched;\n            checker->parameter_named = named;\n            if (parameter._value == 0 ||', '            checker->parameters_watched = checker->refused ? watched : symbol_t{0};\n            checker->parameter_named = checker->refused ? named : symbol_t{0};\n            if (parameter._value == 0 ||')
row("NDF8 a length of no integer type passed over where it has no value (AQ542, _fixed_type)", 'pyco-script/src/semantic/declarations.cpp',
    'if (!integer)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0913, _range(context, length_node)); // valued or not (AQ542)',
    'if (!integer && length.value._value != 0)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0913, _range(context, length_node)); // valued or not (AQ542)')
row("NDF9 a finished component's reports left in the list of the instance that needed it first (AQ543, _finish_component)", 'pyco-script/src/semantic/constants.cpp',
    'checker->diagnostics = reported != nullptr ? reported : diagnostics;\n            checker->reported = nullptr;', 'PYCO_SCRIPT_UNUSED(reported);')
row("NDF10 an enum named, or one of its cases, needing its first case's payload (AQ544, _visit)", 'pyco-script/src/semantic/constants.cpp',
    "                // case's (`_depend_on_enumeration`), which a name of a case made a cycle of (AQ544).\n",
    "                // case's (`_depend_on_enumeration`), which a name of a case made a cycle of (AQ544).\n                _depend_on_enumeration(checker, constant);\n")
row("NDF11 a `T{}` of no struct asking for nothing of its type's default (AQ544, _gather)", 'pyco-script/src/semantic/constants.cpp',
    'if (_literal_structure(checker, context, type_node)._value == 0)\n                {\n                    _depend_on_type_default(', 'if (_literal_structure(checker, context, type_node)._value == 0 && checker->refused)\n                {\n                    _depend_on_type_default(')
row("NDF12 a cycle among an instance's copies alone reported beside its generic's (AQ543, _finish_component)", 'pyco-script/src/semantic/constants.cpp',
    'copies = copies && (_is_record_node(', 'copies = copies && false && (_is_record_node(')
row("NDF13 a node that names an instance never gathered by its type (AQ540, _resolve_constant)", 'pyco-script/src/semantic/constants.cpp',
    'bool gathering = declared.names_instance;', 'bool gathering = declared.names_instance && false;')
row("NDF14 an instance an expression alone names not made before its check (AQ540, _gather_by_type)", 'pyco-script/src/semantic/constants.cpp',
    'else if (written != 0)\n            {\n                _make_instances(', 'else if (written != 0 && checker->refused)\n            {\n                _make_instances(')
row("NDF15 an alias of an instance not known by its type (AQ540, _shape_final)", 'pyco-script/src/semantic/constants.cpp',
    'checker->instance_met = checker->instance_met || kind == syntax::node_kind_t::postfix;', 'PYCO_SCRIPT_UNUSED(kind);')
row("NDF16 an enum instance's case not known by its type (AQ540, _named_case)", 'pyco-script/src/semantic/constants.cpp',
    'enumeration = checker->gathering_by_type ? _instance_record(', 'enumeration = checker->gathering_by_type && checker->refused ? _instance_record(')
row("NLA1 a generic type's argument asked for its layout, held or not (AQ549, _depend_on_named_layouts)", 'pyco-script/src/semantic/constants.cpp',
    '                return;\n            }\n            if (!_is_qualified(checker, context, node, &module))\n            {\n                _depend_on_type_layout(', '                if (checker->refused)\n                {\n                    return;\n                }\n            }\n            if (!_is_qualified(checker, context, node, &module))\n            {\n                _depend_on_type_layout(')
row("NLA3 a case's instance's arguments gathered as an expression's (AQ575, _gather)", 'pyco-script/src/semantic/constants.cpp',
    '_gather_arguments(checker, context, bracket == 0 ? 0 : syntax::child(context.tree, node, bracket));', 'bracket == 0 ? void() : _gather(checker, context, syntax::child(context.tree, node, bracket));', suite_name='semantic')
row("NLA4 the same where the instance's type is its check's to judge (AQ575, _gather)", 'pyco-script/src/semantic/constants.cpp',
    'bracket != 0 && index == bracket ? _gather_arguments(checker, context, part) : _gather(checker, context, part);', '_gather(checker, context, part);', suite_name='semantic')
row("NLA2 a literal's type gathered as an expression, its enum argument's cases with it (AQ549, _gather)", 'pyco-script/src/semantic/constants.cpp',
    '_gather_type(checker, context, type_node); // what else', '_gather(checker, context, type_node); // what else')
row("RCD1 a body's records not reached before its run (AQ548, _resolve_constant)", 'pyco-script/src/semantic/constants.cpp',
    '&& !checker->types_resolved && (_is_body_node(current) || (', '&& !checker->types_resolved && ((_is_body_node(current) && checker->refused) || (')
row("RCD2 a run constant's own records not reached (AQ548, _resolve_constant)", 'pyco-script/src/semantic/constants.cpp',
    '_node_declared(checker, current).run_owed)))\n', '_node_declared(checker, current).run_owed && checker->refused)))\n')
row("RCD3 a record's own records not reached (AQ548, _gather_record)", 'pyco-script/src/semantic/constants.cpp',
    '            _records_met(checker, &pending, _node_kind(node), &checker->dependencies);\n', '            if (_node_kind(node) == _TYPE_NODE || checker->refused)\n            {\n                _records_met(checker, &pending, _node_kind(node), &checker->dependencies);\n            }\n')
row("RCD4 an enum's payloads not reached (AQ548, _gather_record)", 'pyco-script/src/semantic/constants.cpp',
    'uint32_t count = enumeration ? row.field_count : 1u;', 'uint32_t count = enumeration ? 0u : 1u;')
row("RCD5 a signature's parameters not reached (AQ548, _records_met)", 'pyco-script/src/semantic/constants.cpp',
    'operand + 1 < row.count && kept && !by_value; operand += 2)', 'operand + 1 < row.count && kept && !by_value && checker->refused; operand += 2)')
row("RCD6 a distinct type's base not reached (AQ548, _records_met)", 'pyco-script/src/semantic/constants.cpp',
    'case type_kind_t::distinct:\n                    kept = kept && core::push(pending, type_t{operands[1]});\n', 'case type_kind_t::distinct:\n')
row("RCD7 a record labelled for its node in a cycle's error (AQ548, _report_cycle)", 'pyco-script/src/semantic/constants.cpp',
    'bool defined = !_is_record_node(checker, node) && (', 'bool defined = (')
row("RCD8 a record in error for its node in a cycle (AQ548, _finish_component)", 'pyco-script/src/semantic/constants.cpp',
    'if (field != (turn >= members) || _is_record_node(checker, node) || (', 'if (field != (turn >= members) || (')
row("RCD9 a type opened once for each place it is met (AQ548, _records_met)", 'pyco-script/src/semantic/constants.cpp',
    ' || core::find(&met, type._value) != nullptr)\n                {\n                    continue;', ')\n                {\n                    continue;')
row("GN4 a diagnostic passed", 'tests/generator/oracle.cpp',
    'unsupported ? oracle_check_t::unsupported : oracle_check_t::diagnostic;', 'unsupported ? oracle_check_t::unsupported : oracle_check_t::none;', suite_name='generator', rewritten=True)
row("GN5 an unsupported construct passed", 'tests/generator/oracle.cpp',
    'unsupported ? oracle_check_t::unsupported : oracle_check_t::diagnostic;', 'unsupported ? oracle_check_t::none : oracle_check_t::diagnostic;', suite_name='generator', rewritten=True)
TWN = 'tests/generator/twin_tests.cpp'
row("GTW1 a code one form alone has not looked at (_twins_compared)", TWN,
    'if (_holds_code(forms[1 - form]->report->codes, place.code))', 'if (_holds_code(forms[1 - form]->report->codes, place.code) || form == 0)', suite_name='generator')
row("GTW2 a cycle or a run's end the twin alone reports passed wherever it stands (_twins_compared)", TWN,
    ': _reaches_instance_in_error(allocator, twin, from));', ': from < twin.declarations.count);', suite_name='generator')
row("GTW4 the same, whichever structs each form reports to contain themselves (_twins_compared)", TWN,
    'return ruled && _same_structs_in_error(generic, twin) ?', 'return ruled ?', suite_name='generator')
row("GTW5 a generic's own default's report passed with a sound instance of it (_every_instance_in_error)", TWN,
    '            every = _reaches_instance_in_error(allocator, twin, index);', '            every = _reaches_instance_in_error(allocator, twin, index) || instances > 0;', suite_name='generator')
row("GTW6 what a pair may differ by taken for any code (_twins_compared)", TWN,
    'ruled = (cycle || _run_ended(place.code)) && (form == 0', 'ruled = (form == 0', suite_name='generator')
row("GTW7 the other structs on a cycle not taken for its places (judge)", 'tests/generator/oracle.cpp',
    'label < shown.labels.count && code ==', 'label < shown.labels.count && code == 0 && code ==', suite_name='generator')
row("GTW3 an instance's needs missed by its names alone, seen by the pairs (AQ540, _resolve_constant)", 'pyco-script/src/semantic/constants.cpp',
    'bool gathering = declared.names_instance;', 'bool gathering = declared.names_instance && checker->refused;', suite_name='generator')
row("RDL1 a child's line given up at a signal (AQ550, read_line)", 'tests/test/test.cpp',
    'if (!ferror(child) || errno != EINTR)', 'if (!ferror(child) || errno != EINTR || size > 0)', suite_name='runner')
row("RDL2 a sleep ended by a signal (AQ550, sleep_microseconds)", 'tests/test/test.cpp',
    'while (nanosleep(&wait, &wait) != 0 && errno == EINTR)', 'while (nanosleep(&wait, &wait) != 0 && errno == EINTR && microseconds == 0)', suite_name='runner')
row("SGA1 a function's instance signed again by the module's pass (AQ547, _instance_of)", 'pyco-script/src/semantic/generics.cpp',
    '            _signed_apart(checker, made);\n', '')
row("SGA2 an inline function signed again by the module's pass (AQ547, _inline_function)", 'pyco-script/src/semantic/expressions.cpp',
    '            _signed_apart(checker, function);\n', '')
row("SGA3 a misplaced function signed again by the module's pass (AQ547, _misplaced)", 'pyco-script/src/semantic/bodies.cpp',
    '                _signed_apart(checker, function);\n', '')
row("CPY1 an instance's face judged beside its generic's (AQ547, _check_public_faces)", 'pyco-script/src/semantic/declarations.cpp',
    '(row.flags & SYMBOL_ERRONEOUS) || _is_copy(checker, index))\n                {\n                    continue;', '(row.flags & SYMBOL_ERRONEOUS))\n                {\n                    continue;')
row("CPY2 an instance's cases' values judged beside its generic's (AQ547, _check_phases)", 'pyco-script/src/semantic/declarations.cpp',
    '!(row.flags & SYMBOL_ERRONEOUS) && !_is_copy(checker, index))\n                {\n                    _check_case_values(', '!(row.flags & SYMBOL_ERRONEOUS))\n                {\n                    _check_case_values(')
row("GF5 E1402 for two types inferred missing (R5)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'if (!_match(checker, &inference, pattern, actual))', 'if (!_match(checker, &inference, pattern, actual) && false)', rewritten=True)
row("INP1 E1402 naming an argument's first parameter for its second (AQ546, _match)", 'pyco-script/src/semantic/generics.cpp',
    'inference->place = at;', 'inference->place = 0;')
row("INP2 E1403 of an argument's second parameter at the call (AQ546, _match)", 'pyco-script/src/semantic/generics.cpp',
    'inference->origins[at] = inference->argument;', 'inference->origins[at] = at == 0 ? inference->argument : 0u;')
row("FVD1 a function value read before its declaration's slot is taken (AQ545, _call)", 'pyco-script/src/ir/builder.cpp',
    '            _place_t destination = builder->destination;\n            builder->destination = _no_place(builder);\n            // A function\'s call, or a call through a function value',
    '            _place_t destination = builder->destination;\n            // A function\'s call, or a call through a function value', suite_name='codegen')
row("RTR1 a result type's range without the parentheses of its success (_type)", 'pyco-script/src/syntax/parser.cpp',
    'return parser->skipping ? 0 : _node(parser, node_kind_t::result_type, first_token, last, success, error);',
    'return parser->skipping ? 0 : _node(parser, node_kind_t::result_type, _first_token(parser, success), last, success, error);', suite_name='syntax')
row("RTR2 a result type's range without the parentheses of its error (_error_type)", 'pyco-script/src/syntax/parser.cpp',
    '*last = _previous(parser);', '*last = _last_token(parser, error);', suite_name='syntax')
row("LB1 a cycle's definition labelled once a symbol, not once a place (AQ489)", 'pyco-script/src/semantic/constants.cpp',
    '                bool repeated = index > 0 && place == _program_place(checker, component.data[index - 1]);',
    '                bool repeated = index > 0 && _node_symbol(node)._value == _node_symbol(component.data[index - 1])._value;', suite_name='semantic', rewritten=True)
row("RTR3 a result type's range in an expression without its sides' parentheses (_logic)", 'pyco-script/src/syntax/parser.cpp',
    'return _node(parser, node_kind_t::result_type, begun, last, success, error, NODE_JOINED);',
    'return _node(parser, node_kind_t::result_type, first_token, _last_token(parser, error), success, error, NODE_JOINED);', suite_name='syntax')
# ---- carried rows rewritten for the walk's record nodes and an instance only named before the layout (AQ551 to AQ560) ----
row("S24 a cycle's members not made erroneous", 'pyco-script/src/semantic/constants.cpp',
    '                    member.flags |= typed ? SYMBOL_ERRONEOUS | SYMBOL_DEFAULT_ERRONEOUS : SYMBOL_ERRONEOUS;\n                    member.type = typed || member.kind == symbol_kind_t::enum_case ? member.type : TYPE_ERROR;\n',
    '                    PYCO_SCRIPT_UNUSED(typed);\n', rewritten=True)
row("AQ115c a type definition's optional unchecked", 'pyco-script/src/semantic/declarations.cpp',
    '                if (named && _past_limits(', '                if (named && checker->refused && _past_limits(', suite_name='api', rewritten=True)
row("CZ3 the layout walk not into a struct's fields' types (AQ271)", 'pyco-script/src/semantic/constants.cpp',
    '                    kept = !checker->gathering_by_type || core::push(&pending, _row(checker, {field}).type);\n',
    '                    kept = !checker->gathering_by_type || _node_kind(node) == _TYPE_NODE || core::push(&pending, _row(checker, {field}).type);\n', rewritten=True)
row("CT1 an instance's chain nested on the compiler's stack (AQ472)", 'pyco-script/src/semantic/generics.cpp',
    'if (checker->instances_laid_out && (checker->instance_draining == 0 || !checker->deferring_instances))',
    'if (checker->instances_laid_out && (checker->instance_draining == 0 || !checker->deferring_instances || checker->instance_draining > 0))', rewritten=True)
# ---- what a length asks of a type before the records are laid out (AQ551 to AQ560) ----
CST = 'pyco-script/src/semantic/constants.cpp'
DCL = 'pyco-script/src/semantic/declarations.cpp'
row("LMO1 a written optional's layout asked for where it is written (AQ551, _held_optional)", DCL,
    '            if (!checker->instances_laid_out)\n            {\n                symbol_kind_t owner =', '            if (!checker->instances_laid_out && checker->refused)\n            {\n                symbol_kind_t owner =')
row("LMO2 the types owed a limit never judged (AQ552, the module's phases)", DCL,
    'bool limited = !checker->refused && !_limits_judged(checker, 0, 0, {0});', 'bool limited = !checker->refused && !_limits_judged(checker, checker->limits_owed.count, 0, {0});')
row("LMO3 a type inside an instance past a limit reported beside it (AQ552, _inside_a_passed)", DCL,
    'return low > first && range.end._value <=', 'return low > first && first > low && range.end._value <=')
row("LMO4 the instances past a limit searched in the order they were met (AQ552, _passed_in_order)", DCL,
    'return first.start._value != second.start._value ? first.start._value < second.start._value : first.end._value > second.end._value;', 'PYCO_SCRIPT_UNUSED(second);\n            return first.start._value == UINT32_MAX;')
row("LYN1 a cycle through a layout alone no cycle (AQ553, _finish_component)", CST,
    'values = values || _is_value_node(node) || (_is_type_node(node) && _is_record_node(checker, node));', 'values = values || _is_value_node(node);')
row("LYN2 a cycle among an instance's copies quiet though none was reported (AQ554, _finish_component)", CST,
    'if (!copies || core::find(&checker->cycles_met, place) == nullptr)', 'if (!copies)')
row("INM1 an instance completed where it is named (AQ555, _type_instance)", 'pyco-script/src/semantic/generics.cpp',
    '(checker->instances_laid_out && !core::push(&checker->instance_completions, place)))', '!core::push(&checker->instance_completions, place))',
    also=[('pyco-script/src/semantic/generics.cpp', 'if (checker->instances_laid_out && (checker->instance_draining == 0 || !checker->deferring_instances))', 'if (checker->instance_draining == 0 || !checker->deferring_instances)')])
row("INM2 an instance's member typed in the scope of whoever reads it (AQ558, _check_node)", CST,
    'bool entered = in_instance && typed && _type_instance_entered(', 'bool entered = in_instance && typed && checker->refused && _type_instance_entered(')
row("INM3 the user's list taken for the hidden one of the check outside (AQ556, _check_instance)", 'pyco-script/src/semantic/bodies.cpp',
    'checker->reported = outer.reported != nullptr ? outer.reported : shown;', 'checker->reported = shown;')
row("INM4 a record's field read before its type is resolved (AQ557, _read)", DCL,
    'if (!checker->instances_laid_out && member._value != 0 &&', 'if (!checker->instances_laid_out && checker->refused && member._value != 0 &&')
row("DFE1 a default judged against a type its own length is in the cycle of (AQ559, _check_default)", CST,
    'if (_node_declared(checker, {field._value | _TYPE_NODE}).state == _resolution_state_t::visiting)', 'if (_node_declared(checker, {field._value | _TYPE_NODE}).state == _resolution_state_t::visiting && checker->refused)')
row("DFE2 a field whose default alone is in a cycle loses its type (AQ560, _finish_component)", CST,
    'bool typed = field && !_field_in_error(member)', 'bool typed = field && checker->refused && !_field_in_error(member)')
row("CSO1 a case named in its own generic's enum through an instance asks for every case (_gather)", CST,
    '_generic_of(checker, enumeration)._value == _generic_of(checker, checker->gathered_enumeration)._value', 'enumeration._value == (checker->refused ? _generic_of(checker, enumeration) : checker->gathered_enumeration)._value')
# ---- carried rows rewritten for the walks that open a shared part once (AQ563, AQ564) ----
row("GF28 E0615's field path a refused append read as a default (AQ462)", CST,
    '                        _refused(checker);\n                        break;\n                    }\n                    lacking = _type_walk(checker) &&',
    '                        break;\n                    }\n                    lacking = _type_walk(checker) &&', rewritten=True)
row("EVW15 a default's parts stopped at a result, by its type (AQ532, _default_made_of)", CST,
    '                else if (is_result(types, held))\n                {\n                    // Its success values, the first on top.',
    '                else if (is_result(types, held) && checker->refused)\n                {\n                    // Its success values, the first on top.', suite_name='semantic', rewritten=True)
row("EVW17 a result's error taken for its default's part, by its type (AQ532, _default_made_of)", CST,
    '                    // Its success values, the first on top.\n', '                    kept = core::push(&pending, result_error(types, held));\n', suite_name='semantic', rewritten=True)
row("EVW20 a result's first success value alone taken for its default's parts (AQ532, _default_made_of)", CST,
    '                        kept = core::push(&pending, several ? result_at(types, success, index - 1) : success);',
    '                        kept = index > 1 || core::push(&pending, several ? result_at(types, success, index - 1) : success);', suite_name='semantic', rewritten=True)
# ---- a type's shared parts opened once (AQ563, AQ564), and a type past the depth by its own levels ----
row("SHP1 a result's layout made at each place that holds it (AQ564, _type_layout)", DCL,
    'if (known == nullptr && layout.alignment != 0 && !core::insert(&checker->type_layouts, held._value, layout))', 'if (known == nullptr && layout.alignment == 0 && !core::insert(&checker->type_layouts, held._value, layout))')
row("SHP2 a public face's names found again for each constant (AQ563, _private_held)", DCL,
    '            while (checker->private_names.count <= type._value)\n', '            core::clear(&checker->private_names);\n            while (checker->private_names.count <= type._value)\n')
row("SHP3 what a field holds opened at each place that holds it (_held_records)", DCL,
    'if (held._value < BUILT_IN_TYPE_COUNT || _type_met(checker, held))\n                {\n                    continue; // opened once a field', 'if (held._value < BUILT_IN_TYPE_COUNT || (checker->refused && _type_met(checker, held)))\n                {\n                    continue; // opened once a field')
row("SHP4 a type's default made at each place that holds it (_default_value)", CST,
    'if (value._value != 0 && !core::insert(&checker->default_values, type._value, value._value))', 'if (value._value == 0 && !core::insert(&checker->default_values, type._value, value._value))')
row("SHP5 a type without a default looked for at each place that holds it (_lacking_default)", CST,
    '            if (_type_met(checker, type))\n            {\n                return false; // opened once a walk', '            if (checker->refused && _type_met(checker, type))\n            {\n                return false; // opened once a walk')
row("LVL1 a chain of names past the depth followed to its end (_held_optional)", DCL,
    'if (!record && levels_of(types, optional) > bytecode::RECORD_DEPTH_MAXIMUM)', 'if (!record && checker->refused && levels_of(types, optional) > bytecode::RECORD_DEPTH_MAXIMUM)')
row("LVL2 a type past a limit reported again by each that holds it (AQ552, _limits_judged)", DCL,
    '.alignment == 0) || _part_past_limits(checker, owed.type) ||', '.alignment == 0) || (checker->refused && _part_past_limits(checker, owed.type)) ||')
# ---- a function with an error of its text is never run (AQ566), and a match's arm it holds (AQ568) ----
row("SYN1 a function whose text holds an error run (AQ566, _closure_reached)", CST,
    'reach.sound = !(core::at(&tree->nodes, node).flags & syntax::NODE_IN_ERROR);', 'reach.sound = !checker->refused || !(core::at(&tree->nodes, node).flags & syntax::NODE_IN_ERROR);')
row("SYN2 an error the parser read past marks nothing (AQ566, _item)", 'pyco-script/src/syntax/parser.cpp',
    'return _marked(parser, item, first_token, errors);', 'return parser->refused ? _marked(parser, item, first_token, errors) : item;', suite_name='semantic')
row("SYN3 the lexer's errors mark nothing (AQ566, _emit)", 'pyco-script/src/syntax/lexer.cpp',
    'if ((errors != lexer->errors && !core::push(', 'if ((errors != lexer->errors && lexer->refused && !core::push(', suite_name='semantic')
row("SYN4 a lexer's error marks the item before its token (AQ566, _marked)", 'pyco-script/src/syntax/parser.cpp',
    'lexical->data[low] < parser->at)', 'lexical->data[low] <= parser->at)', suite_name='semantic')
row("SYN5 a match as a value judged whole though an arm was not read (AQ568, _match_expression)", 'pyco-script/src/semantic/patterns.cpp',
    '                    match.failed = true;\n                    unknown = true;', '                    unknown = true;')
row("SYN6 a field's text in error says nothing of its default (AQ566, _struct_field)", 'pyco-script/src/syntax/parser.cpp',
    '_marked(parser, _list(parser, node_kind_t::struct_field, mark, first_token, _previous(parser)), first_token, errors);', '_list(parser, node_kind_t::struct_field, mark, first_token, _previous(parser)) + errors * 0;', suite_name='semantic')
row("SYN7 a case's text in error says nothing of its value (AQ566, _enum_case)", 'pyco-script/src/syntax/parser.cpp',
    '_marked(parser, _list(parser, node_kind_t::enum_case, mark, first_token, _previous(parser)), first_token, errors);', '_list(parser, node_kind_t::enum_case, mark, first_token, _previous(parser)) + errors * 0;', suite_name='semantic')
row("SYN8 a fixed array's text in error says nothing of its length (AQ566, a type's `[N]T`)", 'pyco-script/src/syntax/parser.cpp',
    '_previous(parser), _marked(parser, inside, first_token, errors), element);', '_previous(parser), inside + errors * 0, element);', suite_name='semantic')
row("SYN9 the same at an operand (AQ566, _bracket_operand)", 'pyco-script/src/syntax/parser.cpp',
    '_previous(parser), _marked(parser, key, first_token, errors), element);', '_previous(parser), key + errors * 0, element);', suite_name='semantic')
row("SYN10 an operator chain made of what a refusal cut short (AQ572, _operator_list)", 'pyco-script/src/syntax/parser.cpp',
    'if (parser->refused)\n            {\n                return _drop(parser, mark); // an operand', 'if (parser->refused && parser->skipping && mark == UINT32_MAX)\n            {\n                return _drop(parser, mark); // an operand', suite_name='syntax')
# ---- `[K: V]` as a definition's right side (AQ571) ----
row("MPA1 a map's type on a definition's right side a constant (AQ571, _class_of_right)", 'pyco-script/src/semantic/declarations.cpp',
    'if (syntax::type_kind(context.tree, right) != syntax::node_kind_t::map_type)\n', 'if (syntax::type_kind(context.tree, right) != syntax::node_kind_t::map_type || next->_value == 0)\n')
row("MPA2 a map's literal of two names an alias by its form (AQ571, _class_of_right)", 'pyco-script/src/semantic/declarations.cpp',
    'return _class_of_sides(checker, context, syntax::map_type_part(context.tree, right, 0), syntax::map_type_part(context.tree, right, 1), _definition_class_t::constant, next);', 'return _definition_class_t::alias;')
row("MPA3 a map of names nothing declares read as a type (AQ571, _class_of_sides)", 'pyco-script/src/semantic/declarations.cpp',
    'syntax::map_type_part(context.tree, right, 1), _definition_class_t::constant, next);', 'syntax::map_type_part(context.tree, right, 1), _definition_class_t::alias, next);')
# ---- a type past E9918's depth reported once (AQ569), and a `none` in a place in error (AQ570) ----
row("JDG1 a struct that holds an instance past the depth reported beside it (AQ569, _shape_reach)", DCL,
    'uint32_t judged = item.judged != 0 || item.generic != 0 ? item.judged : item.added + 1;', 'uint32_t judged = item.judged;')
row("JDG2 a struct that holds an alias past the depth reported beside it (AQ569, _shape_reach)", DCL,
    '.generic = 0, .judged = item.judged != 0 ? item.judged : item.added + 1})', '.generic = 0, .judged = item.judged})')
row("JDG3 a type within the depth taken for one past it by what holds it (AQ569, _judged_past)", DCL,
    'return judged != 0 && levels - (judged - 1) > bytecode::RECORD_DEPTH_MAXIMUM;', 'return judged != 0 && levels > bytecode::RECORD_DEPTH_MAXIMUM - 1;')
row("NNE1 a `return` of `none` blamed where the result is in error (AQ570, _return)", 'pyco-script/src/semantic/bodies.cpp',
    '            if (same(result, TYPE_ERROR))\n            {\n                _unwanted(checker, context, node, TYPE_ERROR);', '            if (same(result, TYPE_ERROR))\n            {\n                _unwanted(checker, context, node, TYPE_NONE);')
row("NNE2 a `none` assigned to what is in error blamed (AQ570, _assignment)", 'pyco-script/src/semantic/bodies.cpp',
    '_expression(checker, context, value, wanted);\n                    // A span assigned', '_expression(checker, context, value, same(wanted, TYPE_ERROR) ? TYPE_NONE : wanted);\n                    // A span assigned')
row("NNE3 an element `none` of a literal in a place in error blamed (AQ570, _array_literal)", 'pyco-script/src/semantic/expressions.cpp',
    'type_t given = same(expected, TYPE_ERROR) ? TYPE_ERROR : element;', 'type_t given = same(expected, TYPE_ERROR) ? TYPE_NONE : element;')
row("NNE4 a map's `none` in a place in error blamed (AQ570, _map_literal)", 'pyco-script/src/semantic/expressions.cpp',
    'syntax::child(context.tree, entry, 1), same(expected, TYPE_ERROR) ? TYPE_ERROR : value);', 'syntax::child(context.tree, entry, 1), same(expected, TYPE_ERROR) ? TYPE_NONE : value);')
row("NNE5 an arm's `none` in a place in error waits for the other arms' type (AQ570, _defers_none)", 'pyco-script/src/semantic/expressions.cpp',
    '&& !is_optional(&checker->model->types, expected) && !same(expected, TYPE_ERROR);', '&& !is_optional(&checker->model->types, expected);')
row("NNE6 an `if` expression's `none` blamed beside an arm in error (AQ570, _ternary)", 'pyco-script/src/semantic/expressions.cpp',
    '_expression(checker, context, part, same(type, TYPE_NONE) && unknown ? TYPE_ERROR : type);', '_expression(checker, context, part, same(type, TYPE_NONE) && unknown ? TYPE_NONE : type);')
row("NNE7 a `match` expression's, the same (AQ570, _match_expression)", 'pyco-script/src/semantic/patterns.cpp',
    '_expression(checker, context, expression, same(type, TYPE_NONE) && unknown ? TYPE_ERROR : type);', '_expression(checker, context, expression, same(type, TYPE_NONE) && unknown ? TYPE_NONE : type);')
# ---- the sanitize preset's moving storage (AQ561), and the references it found held across a growth ----
row("MOV1 an array's growth within its capacity moves nothing (_moved)", 'pyco-script/src/core/containers.h',
    'if (!stays && !_set_capacity(array, array->capacity))', 'if (!stays && count == 0 && !_set_capacity(array, array->capacity))', suite_name='core', preset='sanitize')
row("MOV2 a hash map's growth within its capacity moves nothing (_moved)", 'pyco-script/src/core/containers.h',
    'if (!stays)\n', 'if (!stays && count == 0)\n', suite_name='core', preset='sanitize')
row("MOV3 room asked for moves the elements all the same (_moved)", 'pyco-script/src/core/containers.h',
    'array->_reserved = asked && count > array->_reserved ? static_cast<uint32_t>(count) : array->_reserved;', 'array->_reserved = asked && count == 0 ? static_cast<uint32_t>(count) : array->_reserved;', suite_name='core', preset='sanitize')
row("MOV4 a move of the setting's charged as a block a run makes (_counting_reallocate)", 'pyco-script/src/vm/vm.cpp',
    'made = made && new_size != old_size;', 'made = made && new_size != 0;', suite_name='semantic', preset='sanitize')
row("MOV5 a move of the setting's numbered as an allocation (_tracking_reallocate)", 'pyco-script/src/core/tracking_allocator.cpp',
    'numbered = new_size != old_size || tracking->counts_moves;', 'numbered = numbered || tracking->counts_moves;', suite_name='core', preset='sanitize')
row("MOV6 a tracker told to number moves numbers none (_tracking_reallocate)", 'pyco-script/src/core/tracking_allocator.cpp',
    'numbered = new_size != old_size || tracking->counts_moves;', 'numbered = new_size != old_size;', suite_name='core', preset='sanitize')
row("MOV7 a refusal passed keeps the blocks still, so what follows it moves nothing (_tracking_reallocate)", 'pyco-script/src/core/tracking_allocator.cpp',
    'tracking->fail_at > tracking->_sequence)', 'tracking->fail_at > 0)', suite_name='core', preset='sanitize')
row("MOV8 a sweep's run up to its refusal moved at every growth (_tracking_reallocate)", 'pyco-script/src/core/tracking_allocator.cpp',
    'tracking->fail_at > tracking->_sequence)', 'tracking->fail_at > tracking->_sequence && false)', suite_name='core', preset='sanitize')
TST = 'tests/test/test.cpp'
row("WD1 the limit never reached", TST, "                if (left == 0)\n                {\n                    _past_limit(watchdog);\n                }\n                // Woken",
    "                if (left == 0 && !_reversion)\n                {\n                    _past_limit(watchdog);\n                }\n                // Woken", flagged=True, suite_name="runner", rewritten=True,
    ctest="pyco-script-runner-ends-a-case-past-its-limit")
row("WD2 the limit read as milliseconds", TST, "uint64_t limit = static_cast<uint64_t>(watchdog.seconds) * 1000;",
    "uint64_t limit = static_cast<uint64_t>(watchdog.seconds);", suite_name="runner", rewritten=True, ctest="pyco-script-runner-keeps-a-case-inside-its-limit")
row("WD5 the limit counted by the clock, so a loaded machine ends a case that would have passed (_left)", TST,
    "(worked >= limit || waited >= limit * _WAITING)", "(worked >= limit || waited >= limit)", suite_name="runner", ctest="pyco-script-runner-keeps-a-case-inside-its-limit")
row("WD6 a case that only waits never ended (_left)", TST,
    "(worked >= limit || waited >= limit * _WAITING)", "(worked >= limit)", suite_name="runner", ctest="pyco-script-runner-ends-a-case-that-only-waits")
row("TL1 the runner's slowest case never said nearing its limit (AQ220)", TST,
    "                bool nearing = case_seconds > 0 && slowest_worked * 2 > case_seconds * 1000000000;", "                bool nearing = false;", suite_name="runner", rewritten=True)
row("TL2 the runner's slowest case taken as its first, not its longest (AQ220)", TST,
    "                    if (slowest_name == nullptr || worked > slowest_worked)", "                    if (slowest_name == nullptr)", suite_name="runner", rewritten=True)
row("HLD1 an interface's row held across its members' signatures (AQ561, _satisfies)", 'pyco-script/src/semantic/expressions.cpp',
    'const symbol_row_t wanted = ', 'const symbol_row_t &wanted = ', suite_name='semantic', preset='sanitize')
row("HLD2 a parameter's row held across an instance's completion (AQ565, _meets_constraints)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'const symbol_row_t row = _row(checker, parameter); // a copy', 'const symbol_row_t &row = _row(checker, parameter); // a copy', suite_name='semantic', preset='sanitize')
row("HLD3 a type's row held across an instance's completion (AQ567, _instances_completed)", 'pyco-script/src/semantic/generics.cpp',
    'const type_row_t row = core::at(&types->rows, at._value);', 'const type_row_t &row = core::at(&types->rows, at._value);', suite_name='semantic', preset='sanitize')
row("HLD4 a definition's row held across the lookup of its name (AQ567, _append_written)", 'pyco-script/src/semantic/declarations.cpp',
    'const symbol_row_t row = _row(checker, definition); // a copy: a lookup', 'const symbol_row_t &row = _row(checker, definition); // a copy: a lookup', suite_name='semantic', preset='sanitize')
row("HLD5 a record's row held across its fields' layouts, each made by need (AQ587, _layout)", 'pyco-script/src/semantic/declarations.cpp',
    'const symbol_row_t holder = enumeration ?', 'const symbol_row_t &holder = enumeration ?', suite_name='semantic', preset='sanitize')

# ---- faults found by the drawn pairs and orders, and by a refusal at any push (AQ576 to AQ579) ----

row("STP1 the checker's five tables of its symbols pushed to with no room taken first: a refusal between two leaves them unequal, and an instance made after it is read past the end of one", "pyco-script/src/semantic/declarations.cpp",
    "            if (!core::reserve_each(rows, &model->symbols, &checker->declared, &checker->type_declared, &checker->signature_declared, &checker->body_declared) || !core::push(&model->symbols, added) ||",
    "            if (rows == 0 || !core::push(&model->symbols, added) ||", suite_name='semantic')
row("STP2 a converted pair known before it has its record's room: met again after a refusal, it is read past the records", "pyco-script/src/semantic/declarations.cpp",
    "            bool kept = core::reserve_grown(&model->conversions, uint64_t{model->conversions.count} + 1) && core::reserve_grown(&model->conversion_methods, uint64_t{pair.first_method} + members) &&",
    "            bool kept =", suite_name='semantic')
row("STP3 room taken in the first alone of the arrays kept in step", "pyco-script/src/core/containers.h",
    "            return (reserve_grown(arrays, count) && ...);",
    "            return (reserve_grown(arrays, count) || ...);", suite_name='core')
row("NLA5 a call of an instance already in error goes on, its run built from it", "pyco-script/src/semantic/semantic_calls.cpp",
    "&instance) || (_row(checker, instance).flags & SYMBOL_ERRONEOUS) != 0;",
    "&instance);", suite_name='semantic')
row("NLA6 a type written in an instance's length or default measured at once, not owed", "pyco-script/src/semantic/declarations.cpp",
    "checker->checking_type || value)",
    "checker->checking_type || (value && !instance))", suite_name='semantic')
row("NLA7 an instance made after its generic's default is in error takes the error alone, its field read as untyped", "pyco-script/src/semantic/generics.cpp",
    ".flags = row.flags & (SYMBOL_ERRONEOUS | SYMBOL_DEFAULT_ERRONEOUS), .target = owner});",
    ".flags = row.flags & SYMBOL_ERRONEOUS, .target = owner});", suite_name='semantic')
row("RFT1 a run's fault beside an error said nowhere", "pyco-script/src/semantic/declarations.cpp",
    "            model->run_faulted = checker.run_faulted;",
    "            model->run_faulted = false;", suite_name='semantic')
row("HLO1 an instance laid out by need left behind by containment, its holder of no size (AQ582)", DCL,
    "                if (made < checker->laid.count && checker->laid.data[made] == _laid_t::done)",
    "                if (made < checker->laid.count && checker->laid.data[made] == _laid_t::done && false)", suite_name='semantic')
row("HLO2 an instance laid out as none by need never laid out again (AQ582)", DCL,
    "checker->laid.data[made] = layout.alignment != 0 ? _laid_t::done : _laid_t::none;",
    "checker->laid.data[made] = _laid_t::done;", suite_name='semantic')
row("HLO3 an instance's limit said again when its holder is laid out (AQ582)", DCL,
    "checker->laid.data[record._value] = limited ? _laid_t::limited : _laid_t::done;",
    "checker->laid.data[record._value] = _laid_t::done;", suite_name='semantic')
row("RLM1 a run made over a type past its limits (AQ583)", CST,
    " || !_closure_lays_out(checker, growth))",
    " || (!_closure_lays_out(checker, growth) && false))", suite_name='semantic')
row("RLM2 a generic's own type asked for a size, its runs not made (AQ583)", DCL,
    "!is_fixed(types, held)) || mentions_parameter(types, held))",
    "!is_fixed(types, held)))", suite_name='semantic')
row("RLM3 a run's types laid out as far as the check has come, not by the types alone (AQ583)", DCL,
    "            return _type_layout(checker, held, nullptr).alignment != 0;",
    "            return _type_layout(checker, held, &checker->layouts).alignment != 0;", suite_name='semantic')
row("RLM4 a fixed array past its limits measured as within them (AQ583)", DCL,
    "            return layouts == nullptr && _past_limits(layout) ?",
    "            return layouts == nullptr && _past_limits(layout) && false ?", suite_name='semantic')
row("DFK1 a field in error by its default alone laid out as none (AQ584)", DCL,
    "bytecode::layout_t own = _field_in_error(member) ?",
    "bytecode::layout_t own = (member.flags & SYMBOL_ERRONEOUS) ?", suite_name='semantic')
row("DFK2 what such a field holds no edge of its record's (AQ584)", DCL,
    "            if (_field_in_error(row))\n            {\n                return true;",
    "            if (row.flags & SYMBOL_ERRONEOUS)\n            {\n                return true;", suite_name='semantic')
row("DFK3 the same in an instance opened (AQ584)", DCL,
    "kept = _field_in_error(opened) || core::push(pending, opened.type);",
    "kept = (opened.flags & SYMBOL_ERRONEOUS) || core::push(pending, opened.type);", suite_name='semantic')
row("DFK4 its read of no type (AQ584)", "pyco-script/src/semantic/semantic_calls.cpp",
    "            if (_field_in_error(row))\n            {\n                return ERROR_OPERAND;",
    "            if (row.flags & SYMBOL_ERRONEOUS)\n            {\n                return ERROR_OPERAND;", suite_name='semantic')
row("LST1 a refused compile's list left as it stood (AQ580)", "pyco-script/src/api/compiler.cpp",
    "        if (compiled == compiled_t::refused)\n        {\n            diagnostics::finish_empty(",
    "        if (compiled == compiled_t::refused && false)\n        {\n            diagnostics::finish_empty(", suite_name='api')
row("WLK1 a fixed array's bytes read as a header's address, past its end when they're fewer (AQ585)", 'pyco-script/src/compile_time/compile_time.cpp',
    "                    if (!fixed)\n                    {\n                        memcpy(&word, top.at, sizeof(word));\n                    }\n",
    "                    memcpy(&word, top.at, sizeof(word));\n", suite_name='semantic', preset='sanitize')
row("SX4 a cycle's structs not in error", DCL,
    "                _row(checker, structure).flags |= SYMBOL_ERRONEOUS;\n                if (_is_own_instance(checker, structure._value))\n                {\n"
    "                    _row(checker, _row(checker, structure).target).flags |= SYMBOL_ERRONEOUS; // every instance of it is (03 R8)\n                }\n"
    "                for (uint32_t field = from; field < from + count; field++)\n                {\n                    symbol_row_t &row = _row(checker, {field});\n"
    "                    row.flags = (row.flags | SYMBOL_ERRONEOUS) & ~SYMBOL_DEFAULT_ERRONEOUS; // by its type, whatever its default\n                }\n",
    "                PYCO_SCRIPT_UNUSED(count);\n", rewritten=True)
row("GY10 a held instance not opened where it is laid out", DCL,
    '                        kept = _field_in_error(opened) || core::push(pending, opened.type);',
    '                        kept = _field_in_error(opened) || true;', rewritten=True)
row("TY1s the type table reserved exactly, one more each time", "pyco-script/src/semantic/types.cpp",
    "            if (!core::reserve_grown(&table->operands, uint64_t{first} + operands.count) || !core::reserve_each(uint64_t{handle} + 1, &table->rows, &table->_same_hash) ||",
    "            if (!core::reserve(&table->operands, first + operands.count) || !core::reserve(&table->rows, handle + 1) || !core::reserve(&table->_same_hash, handle + 1) ||", suite_name='semantic', preset='sanitize', rewritten=True)

# ---- memory no block of ours holds, poisoned (AQ586) ----
TRK = 'pyco-script/src/core/tracking_allocator.cpp'
ARN = 'pyco-script/src/core/arena.cpp'
row("PSN1 a tracker's guard left open to the sanitizer (_set_guard)", TRK,
    "            memset(guard, _GUARD_FILL, TRACKING_GUARD_SIZE);\n            core::poison(guard, TRACKING_GUARD_SIZE);",
    "            memset(guard, _GUARD_FILL, TRACKING_GUARD_SIZE);", suite_name='core', preset='sanitize')
row("PSN2 the same, held by the read planted past a block alone", TRK,
    "            memset(guard, _GUARD_FILL, TRACKING_GUARD_SIZE);\n            core::poison(guard, TRACKING_GUARD_SIZE);",
    "            memset(guard, _GUARD_FILL, TRACKING_GUARD_SIZE);", suite_name='core', preset='sanitize', ctest='pyco-script-a-read-past-a-block-is-stopped-on')
row("PSN3 a guard left open after its check (_guard_intact)", TRK,
    "            core::poison(guard, TRACKING_GUARD_SIZE);\n            return intact;",
    "            return intact;", suite_name='core', preset='sanitize')
row("PSN4 a block's guard left open when its growth is refused (_tracking_reallocate)", TRK,
    "                core::poison(old_guard, TRACKING_GUARD_SIZE); // the block stays as it was\n",
    "", suite_name='core', preset='sanitize')
row("PSN5 a block given back with the poison an arena left inside it (_give_back)", TRK,
    "            core::unpoison(record._pointer, record._size + TRACKING_GUARD_SIZE);\n            memset(record._pointer,",
    "            core::unpoison(static_cast<uint8_t *>(record._pointer) + record._size, TRACKING_GUARD_SIZE);\n            memset(record._pointer,", suite_name='core', preset='sanitize')
row("PSN6 an arena's blocks with no gap between them (_after)", ARN,
    "constexpr size_t _GAP = PYCO_SCRIPT_ADDRESS_SANITIZED ? 16 : 0;",
    "constexpr size_t _GAP = 0;", suite_name='core', preset='sanitize')
row("PSN7 the same, held by the read planted past an arena's block alone", ARN,
    "constexpr size_t _GAP = PYCO_SCRIPT_ADDRESS_SANITIZED ? 16 : 0;",
    "constexpr size_t _GAP = 0;", suite_name='core', preset='sanitize', ctest='pyco-script-a-read-past-an-arenas-block-is-stopped-on')
row("PSN8 a gap past its chunk's end (_after)", ARN,
    "                return next < capacity ? next : capacity;",
    "                return next < capacity ? next : next;", suite_name='core', preset='sanitize')
row("PSN9 a new chunk's bytes left open (_grow)", ARN,
    "            core::poison(_data(chunk), _capacity(chunk));\n",
    "", suite_name='core', preset='sanitize')
row("PSN10 what a shrink gives back left open (_arena_reallocate)", ARN,
    "                core::poison(static_cast<uint8_t *>(pointer) + new_size, old_size - new_size);\n",
    "", suite_name='core', preset='sanitize')
row("PSN11 what a move gives back left open (_arena_reallocate)", ARN,
    "            core::poison(pointer, old_size);\n",
    "", suite_name='core', preset='sanitize')
row("PSN12 a freed block left open (_arena_free)", ARN,
    "            core::poison(pointer, size);\n",
    "            PYCO_SCRIPT_UNUSED(pointer);\n            PYCO_SCRIPT_UNUSED(size);\n", suite_name='core', preset='sanitize')
row("PSN13 what a rewind gives back left open (_fill_released)", ARN,
    "            core::poison(bytes, count);\n",
    "", suite_name='core', preset='sanitize')
row("PSN14 a chunk given back poisoned (trim)", ARN,
    "                core::unpoison(_data(chunk), _capacity(chunk));\n",
    "", suite_name='core', preset='sanitize')
row("PSN15 a block grown in place left closed past its old end (_arena_reallocate)", ARN,
    "                    core::unpoison(pointer, new_size);\n",
    "", suite_name='core', preset='sanitize')
VMC = 'pyco-script/src/vm/vm.cpp'
row("PSN16 a frame's memory open to its rounded end (_hold_memory)", VMC,
    "                    core::unpoison(frame->memory, size);",
    "                    core::unpoison(frame->memory, needed);", suite_name='vm', preset='sanitize')
row("PSN17 the same in a chunk of its own (_hold_memory)", VMC,
    "core::unpoison(frame->memory, held ? size : 0);",
    "core::unpoison(frame->memory, held ? needed : 0);", suite_name='vm', preset='sanitize')
row("PSN18 the first, held by the read planted past a frame alone", VMC,
    "                    core::unpoison(frame->memory, size);",
    "                    core::unpoison(frame->memory, needed);", suite_name='vm', preset='sanitize', ctest='pyco-script-a-read-past-a-frame-is-stopped-on')
row("PSN19 a returned frame's memory left open (_release_memory)", VMC,
    "context->chunks[context->chunk].bytes + context->used - frame->memory));",
    "context->chunks[context->chunk].bytes + context->used - frame->memory) * 0);", suite_name='vm', preset='sanitize')
row("PSN20 a trap's frames left open by the next run (run)", VMC,
    "                    core::poison(context->chunks[index].bytes, context->chunks[index].size);",
    "                    core::poison(context->chunks[index].bytes, context->chunks[index].size * 0);", suite_name='vm', preset='sanitize')
row("PSN21 a chunk made open (_next_chunk)", VMC,
    "                    core::poison(bytes, chunk);",
    "                    core::poison(bytes, chunk * 0);", suite_name='vm', preset='sanitize')
row("PSN22 the first state's chunk made open (create)", VMC,
    "                    core::poison(bytes, context->memory_chunk_size);",
    "                    core::poison(bytes, context->memory_chunk_size * 0);", suite_name='vm', preset='sanitize')
row("PSN23 a chunk of a frame's own freed closed (_free_relocated)", VMC,
    "                    core::unpoison(frame->memory, context->chunks[context->chunk].size);",
    "                    core::unpoison(frame->memory, context->chunks[context->chunk].size * 0);", suite_name='vm', preset='sanitize')
row("PSN24 a chunk too small freed closed (_next_chunk)", VMC,
    "                    core::unpoison(context->chunks[next].bytes, context->chunks[next].size);",
    "                    core::unpoison(context->chunks[next].bytes, context->chunks[next].size * 0);", suite_name='vm', preset='sanitize')
row("PSN25 the chunks `shrink` frees given back closed", VMC,
    "                    if constexpr (_POISONS_CHUNKS)\n                    {\n                        core::unpoison(context->chunks[index].bytes, context->chunks[index].size);",
    "                    if constexpr (_POISONS_CHUNKS)\n                    {\n                        core::unpoison(context->chunks[index].bytes, context->chunks[index].size * 0);", suite_name='vm', preset='sanitize')
row("PSN26 a context's chunks given back closed (_free_chunks)", VMC,
    "                if constexpr (_POISONS_CHUNKS)\n                {\n                    core::unpoison(context->chunks[index].bytes, context->chunks[index].size);",
    "                if constexpr (_POISONS_CHUNKS)\n                {\n                    core::unpoison(context->chunks[index].bytes, context->chunks[index].size * 0);", suite_name='vm', preset='sanitize')

# ---- AQ588: a refused push read as an answer (semantic_calls.cpp) ----
row("LRF1 a constant case's value refused its place read as no constant (AQ588, _case_value)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                if (constant && !core::push(&members, folded))\n                {\n                    _refused(checker);\n                }",
    "                constant = constant && core::push(&members, folded);")
row("LRF2 a built-in's parameter type refused its place read as unbound (AQ588, the arguments of a generic's call)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                        if (ready && !core::push(&given, taken))\n                        {\n                            _refused(checker);\n                        }",
    "                        ready = ready && core::push(&given, taken);")
_HELD_STEP = "                if (!core::push(&checker->held_fields, step))\n                {\n                    _refused(checker);\n                    break; // the path counts the steps it has, since `_overlaps` reads each\n                }\n                path.field_count++;"
_HELD_STEP_LOST = "                if (!core::push(&checker->held_fields, step))\n                {\n                    _refused(checker);\n                }\n                path.field_count++;"
_HELD = "                uint32_t step = element ? _ELEMENT_STEP : _selector_step(checker, context, suffix);\n"
_HELD_RECEIVER = "                uint32_t step = _kind(context, suffix) == syntax::node_kind_t::bracket ? _ELEMENT_STEP : _selector_step(checker, context, suffix);\n"
row("LRF3 an argument's path counts the step refused its place (AQ588, _held)", 'pyco-script/src/semantic/semantic_calls.cpp', _HELD + _HELD_STEP, _HELD + _HELD_STEP_LOST)
row("LRF4 a receiver's path counts the step refused its place (AQ588, _held_receiver)", 'pyco-script/src/semantic/semantic_calls.cpp', _HELD_RECEIVER + _HELD_STEP, _HELD_RECEIVER + _HELD_STEP_LOST)
row("LRF5 a call's result refused its type quiet in error (AQ588, _generic_call)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "result_type(types, row.type), &result))\n            {\n                _refused(checker);\n", "result_type(types, row.type), &result))\n            {\n")
row("LRF6 a generic named inside another's body refused its signature quiet in error (AQ588)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                    result = {.type = signature, .value = {0}};\n                }\n                else\n                {\n                    _refused(checker);\n                }",
    "                    result = {.type = signature, .value = {0}};\n                }")
_MET = "                kept = core::insert(&met, at._value, true);\n"
_MET_LOST = "                if (!kept)\n                {\n                    break;\n                }\n"
row("LRF7 a type met by a constraint refused its note, the next push's answer over it (AQ588, _instances_completed)", 'pyco-script/src/semantic/generics.cpp',
    _MET + _MET_LOST + "                const type_row_t row = ", _MET + "                const type_row_t row = ")
row("LRF8 a type an instance reaches refused its note, the next push's answer over it (AQ588, a completion's drain)", 'pyco-script/src/semantic/generics.cpp',
    _MET + _MET_LOST + "                const type_row_t &type_row = ", _MET + "                const type_row_t &type_row = ")
row("LRF9 a generic named with its type arguments refused their list quiet in error (AQ588, _generic_value)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "            if (failed)\n            {\n                _refused(checker);\n            }\n            for (uint32_t place = 0; place < row.field_count && !failed; place++)\n            {\n                uint32_t written = ",
    "            for (uint32_t place = 0; place < row.field_count && !failed; place++)\n            {\n                uint32_t written = ")
row("LRF10 a signature refused in its making given as made (AQ588, _signature_needed)", 'pyco-script/src/semantic/constants.cpp',
    "                return false; // it may not be made, and no one is to read it (AQ588)", "                return true;")
row("LRF11 a nominal type given back with its name refused (AQ588, _intern_named)", 'pyco-script/src/semantic/types.cpp',
    "if (!core::reserve_grown(&table->names, uint64_t{table->rows.count} + 1) || !_intern(table, kind, operands, type))", "if (!_intern(table, kind, operands, type))")
row("LRF12 a constant's trap reported though its message's copy was refused (AQ588, compile_time.cpp)", 'pyco-script/src/compile_time/compile_time.cpp',
    "else if (state->recording.refused) // the copy", "else if (trap == bytecode::trap_t::out_of_memory && state->recording.refused) // the copy", suite_name='spec')
# AQ589: a reference to an element of a fixed array past the first.
row("FEL1 an element's reference found in the first element alone (AQ589, _field_at_leaf)", 'pyco-script/src/ir/ir_verifier.cpp',
    "if (leaves == 0 || leaf >= row.leaves)", "if (leaves == 0 || leaf >= leaves)", suite_name='ir')
row("FEL2 a reference taken for its element's first leaf wherever it stands (AQ589, _field_at_leaf)", 'pyco-script/src/ir/ir_verifier.cpp',
    "leaf %= leaves;\n                    continue;", "leaf = 0;\n                    continue;", suite_name='ir')
row("FEL3 a row's first operand read before its form, in a function of none (AQ591, _fixed_index_folds)", 'pyco-script/src/codegen/selection.cpp',
    "if (form != ir::form_t::fixed_load && form != ir::form_t::fixed_store)", "if (form != ir::form_t::fixed_load && form != ir::form_t::fixed_store && row.operand_count > 0)", suite_name='codegen')
# AQ498's rows over the marked run's one report (AQ593).
row("OQ2 a trapping constant's twin not held to return before its assertion (AQ498)", 'tests/generator/oracle.cpp',
    "if (side == 0 && run.ended != _marker_t::reached && run.ended != _marker_t::limited)", "if (side == 0 && run.ended != _marker_t::reached && run.ended != _marker_t::limited && false)", suite_name='generator', rewritten=True)
row("OQ3 a trapping constant's twin not held to trap in its own assertion (AQ498)", 'tests/generator/oracle.cpp',
    "(run.ended != _marker_t::trapped || run.trap != named))", "(run.ended != _marker_t::trapped || run.trap != named) && false)", suite_name='generator', rewritten=True)
# AQ593: a drawn constant whose call's work passes compile-time evaluation's limits, judged as its call.
row("LMC1 a constant past the step limit a diagnostic as any other (AQ593, _constants_trapped)", 'tests/generator/oracle.cpp',
    "shown.code == diagnostics::code_t::e9903 && _work_limit(shown.message);", "shown.code == diagnostics::code_t::e9903 && _work_limit(shown.message) && false;", suite_name='generator')
row("LMC2 the constants after it left as they are in its twin (AQ593, _judge_constants_trapped)", 'tests/generator/oracle.cpp',
    "limited > 0 && !_add_quiet_constants(program, trapped)", "limited > trapped->count && !_add_quiet_constants(program, trapped)", suite_name='generator')
row("LMC3 its call's run held to no work (AQ593, _place_constants_trapped)", 'tests/generator/oracle.cpp',
    "run.ended == _marker_t::unbuilt || nothing || (run.ended != _marker_t::limited && !worked)", "run.ended == _marker_t::unbuilt || (nothing && worked && false)", suite_name='generator')
row("LMC4 the depth limit taken for the work's (AQ593, _work_limit)", 'tests/generator/oracle.cpp',
    'core::find(message, core::text("step limit"), &at)', 'core::find(message, core::text("limit"), &at)', suite_name='generator')
row("LMC5 a trapping constant's twin that ends at a run's limit first a difference (AQ593, _judge_constants_trapped)", 'tests/generator/oracle.cpp',
    "report->trap != named && !_limit_trap(report->trap)", "report->trap != named", suite_name='generator')

# ---- a list the grammar wants one item of, empty (AQ599) ----
row("EMP1 type parameters' brackets with nothing in them taken (AQ599, _type_parameters)", 'pyco-script/src/syntax/parser.cpp',
    'while (_listed(parser, first, token_kind_t::right_bracket))\n            {\n                uint32_t parameter_token', 'while (_listed(parser, first, token_kind_t::right_bracket) && _kind(parser) != token_kind_t::right_bracket)\n            {\n                uint32_t parameter_token', suite_name='syntax')
row("EMP2 a case's parentheses with no payload in them taken (AQ599, _enum_case)", 'pyco-script/src/syntax/parser.cpp',
    'while (_listed(parser, first, token_kind_t::right_parenthesis))\n                {\n                    uint32_t field_token', 'while (_listed(parser, first, token_kind_t::right_parenthesis) && _kind(parser) != token_kind_t::right_parenthesis)\n                {\n                    uint32_t field_token', suite_name='syntax')
row("EMP3 a pattern's parentheses with no binding in them taken (AQ599, _pattern)", 'pyco-script/src/syntax/parser.cpp',
    'while (_listed(parser, first, token_kind_t::right_parenthesis))\n                    {\n                        if (_kind(parser) == token_kind_t::identifier)', 'while (_listed(parser, first, token_kind_t::right_parenthesis) && _kind(parser) != token_kind_t::right_parenthesis)\n                    {\n                        if (_kind(parser) == token_kind_t::identifier)', suite_name='syntax')

# ---- a constant's call that takes a local by `&mutable` (AQ600) ----
row("LAR1 a local passed by `&mutable` sound though its operand is an error (AQ600, _mutable_argument)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'passed = _symbol_operand(checker, context, inner, variable).type;', 'PYCO_SCRIPT_UNUSED(_symbol_operand(checker, context, inner, variable));\n                passed = _row(checker, variable).type;')

# ---- a constant's expression names nothing outside it through an inline function (AQ601) ----
row("CAP1 a variable outside a constant captured inside it as one of its own (AQ601, _body_lookup)", 'pyco-script/src/semantic/declarations.cpp',
    'symbol_t capture = _captured(checker, body, outer, body->in_constant);', 'symbol_t capture = _captured(checker, body, outer, false);', suite_name='semantic')
row("CAP2 the same of `this` (AQ601, _receiver_in)", 'pyco-script/src/semantic/declarations.cpp',
    'return _captured(checker, body, outer, body->in_constant);', 'return _captured(checker, body, outer, false);', suite_name='semantic')
row("CAP3 the same through a second inline function (AQ601, _captured)", 'pyco-script/src/semantic/declarations.cpp',
    '(variable.flags & (SYMBOL_ERRONEOUS | SYMBOL_OUTSIDE_CONSTANT))', '(variable.flags & SYMBOL_ERRONEOUS)', suite_name='semantic')
row("CAP4 a constant naming its inline function's capture reported whole, not at the name (AQ601, _symbol_operand)", 'pyco-script/src/semantic/expressions.cpp',
    'if (context.requires_constant || (row.flags & SYMBOL_OUTSIDE_CONSTANT))', 'if (row.flags & SYMBOL_OUTSIDE_CONSTANT)', suite_name='semantic')
# The same reversion, over the text AQ601 changed.
row("MD9 this a constant in a method", 'pyco-script/src/semantic/declarations.cpp',
    '            if (context.requires_constant || (receiver._value != 0 &&', '            if ((context.requires_constant && !_reversion) || (receiver._value != 0 &&', flagged=True, rewritten=True)

# ---- 05-1c: an enum's instance's cases (AQ604), built-in methods in a constant (AQ605), conversions as values (AQ606,
# AQ607) and a step's optional (AQ608) ----
row("ENI1 a conversion to an enum asks for none of its cases (AQ604, _convert_enumeration)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '            if (!_cases_needed(checker, enumeration))\n', '            if (checker->refused && !_cases_needed(checker, enumeration))\n')
row("ENI2 a conversion named as a value asks for none (AQ604, _conversion_value)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '(is_enumeration(types, target) && !_cases_needed(', '(is_enumeration(types, target) && checker->refused && !_cases_needed(')
row("ENI3 an enum's instance with no case named gives the walk no edge (AQ604, _gather)", 'pyco-script/src/semantic/constants.cpp',
    '            if (bracket != 0 && checker->gathering_by_type)\n', '            if (bracket != 0 && checker->gathering_by_type && checker->refused)\n')
row("ENI4 an alias of one gives none (AQ604, _depend)", 'pyco-script/src/semantic/constants.cpp',
    '                    symbol = _instance_record(checker, _definition_written(checker, named, false)); // an alias of an instance (AQ604)\n', '                    PYCO_SCRIPT_UNUSED(named);\n')
row("BIM1 a string's method in a constant owes no run (AQ605, _string_method)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'if (method->resolution != resolution_t::string_length)', 'if (method->resolution != resolution_t::string_length && checker->refused)')
row("BIM2 an array's owes none (AQ605, _array_method)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'if (resolution != resolution_t::array_length)', 'if (resolution != resolution_t::array_length && checker->refused)')
row("BIM3 a map's owes none (AQ605, _map_method)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'if (resolution != resolution_t::map_length)', 'if (resolution != resolution_t::map_length && checker->refused)')
row("CVV1 a conversion's value taken for an instance's name (AQ606, _held_value)", 'pyco-script/src/ir/builder.cpp',
    'semantic::symbol(builder->model, _symbol(builder, node)).kind != semantic::symbol_kind_t::built_in_function &&', '(semantic::symbol(builder->model, _symbol(builder, node)).kind != semantic::symbol_kind_t::built_in_function || !_stopped(builder)) &&', suite_name='semantic')
row("CVV2 an enum asked for a number by a conversion's form (AQ606, _conversion_covers)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'if (enumeration || is_enumeration(types, from))', 'if (enumeration && is_enumeration(types, from))')
row("CVR1 `checked_convert` of a value that is no scalar read as one (AQ607, _checked)", 'pyco-script/src/ir/builder.cpp',
    '            if (is_structure(value_type))\n            {\n                // A value that is no scalar converts', '            if (is_structure(value_type) && _stopped(builder))\n            {\n                // A value that is no scalar converts', suite_name='semantic')
row("OUT1 `saturating_convert` of a value that is no scalar read as one (AQ610, _converts_outright)", 'pyco-script/src/ir/builder.cpp',
    'return built_in == semantic::built_in_t::saturating_convert || built_in == semantic::built_in_t::wrapping_convert', 'return built_in == semantic::built_in_t::wrapping_convert', suite_name='semantic')
row("OUT2 `wrapping_convert` of one (AQ610, _converts_outright)", 'pyco-script/src/ir/builder.cpp',
    'return built_in == semantic::built_in_t::saturating_convert || built_in == semantic::built_in_t::wrapping_convert', 'return built_in == semantic::built_in_t::saturating_convert', suite_name='semantic')
row("OUT3 `bit_cast` of one (AQ610, _converts_outright)", 'pyco-script/src/ir/builder.cpp',
    'built_in == semantic::built_in_t::wrapping_convert || built_in == semantic::built_in_t::bit_cast;\n        }\n\n        // A built-in scalar', 'built_in == semantic::built_in_t::wrapping_convert;\n        }\n\n        // A built-in scalar', suite_name='semantic')
row("OUT4 a distinct vector's conversion given its components' absolute values (AQ610, _built_in_form)", 'pyco-script/src/ir/builder.cpp',
    'if (_converts_outright(built_in) && is_structure(result))', 'if (_converts_outright(built_in) && is_structure(result) && !is_vector(builder->ir, result))', suite_name='semantic')
row("STE1 a map's conversion with no type recorded for the step after it (AQ612, _record_rooted)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'is_fixed(types, root) || is_map(types, root) || is_structure(types, root)', 'is_fixed(types, root) || is_structure(types, root)')
row("STE2 a deliberate conversion's result with none (AQ612, _deliberate_held)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '            _record(context, arguments, result.type, result.value);\n            if (!is_untyped(&checker->model->types, from))', '            PYCO_SCRIPT_UNUSED(context);\n            PYCO_SCRIPT_UNUSED(arguments);\n            if (!is_untyped(&checker->model->types, from))')
row("OWR1 a value folded over a call that isn't taken kept in a constant that runs (AQ613, _expression)", 'pyco-script/src/semantic/expressions.cpp',
    'if (checker->runs_asked != asked)', 'if (checker->runs_asked != asked && checker->refused)')
row("OWR2 the calls a nested node met counted as the constant's (AQ613, _run_state_given_back)", 'pyco-script/src/semantic/constants.cpp',
    '            checker->runs_asked = kept.asked;\n', '')
row("SPL1 a string's methods through `?.` without `split` (AQ615, is_string_method)", 'pyco-script/src/semantic/semantic.h',
    'resolution <= resolution_t::string_split;', 'resolution < resolution_t::string_split;')
row("SPL2 `split`'s pieces through `?.` made present as a scalar (AQ615, _optional_step)", 'pyco-script/src/ir/builder.cpp',
    'bool placed = split || resolution == semantic::resolution_t::string_trim;', 'bool placed = resolution == semantic::resolution_t::string_trim;')
row("AQ142b the builder's `?.` step without a string's methods", 'pyco-script/src/ir/builder.cpp',
    "            if (semantic::is_string_method(resolution))\n            {\n                // A string's own method on the value", "            if (false && semantic::is_string_method(resolution))\n            {\n                // A string's own method on the value", suite_name='ir', rewritten=True)
row("WRT1 a target's indexes evaluated after its values (AQ618, _assign)", 'pyco-script/src/ir/builder.cpp',
    'const value_t *indexes = builder->deferred_indexes.data + parts.first;', 'const value_t *indexes = nullptr;', suite_name='vm')
row("WRT2 a written path's elements bound as its indexes are taken (AQ616, _written_place)", 'pyco-script/src/ir/builder.cpp',
    'bool own = indexes == nullptr && !read;', 'bool own = indexes == nullptr && !read && false;', suite_name='vm')
row("WRT3 an element target's own index taken once its array is bound (AQ616, _element_target)", 'pyco-script/src/ir/builder.cpp',
    '            bool own = indexes == nullptr;\n            if (own && !_path_indexes(builder, target, end', '            if (indexes == nullptr)\n            {\n                found->array = _written_place(builder, target, end - 1);\n                found->index = _value(builder, _child(builder, suffix, 0));\n                return true;\n            }\n            bool own = indexes == nullptr;\n            if (own && !_path_indexes(builder, target, end', suite_name='vm')
row("WRT4 a map's record key not kept from what its value changes (AQ618, _target_parts)", 'pyco-script/src/ir/builder.cpp',
    'bool changes = _count(builder, names) > 1 || _later_changes(builder, expressions, 0, _count(builder, expressions));', 'bool changes = _count(builder, names) > 1 || (_later_changes(builder, expressions, 0, _count(builder, expressions)) && false);', suite_name='vm')
row("WRT5 nor from what an earlier target writes (AQ621, _target_parts)", 'pyco-script/src/ir/builder.cpp',
    'bool changes = _count(builder, names) > 1 || _later_changes(builder, expressions, 0, _count(builder, expressions));', 'bool changes = _later_changes(builder, expressions, 0, _count(builder, expressions)) || _later_changes(builder, names, index + 1, _count(builder, names));', suite_name='vm')
row("OST1 a `?.` step's mutable method given a copy of an element's optional (AQ617, _optional_steps)", 'pyco-script/src/ir/builder.cpp',
    'semantic::SYMBOL_MUTABLE) != 0 && _through_element(builder, node, first);', 'semantic::SYMBOL_MUTABLE) != 0 && _through_element(builder, node, first) && false;', suite_name='vm')
row("OST2 an interface's member given the optional itself there (AQ617, _call)", 'pyco-script/src/ir/builder.cpp',
    'made.stepped ? _optional_value(builder, reached) : reached;', 'reached;', suite_name='vm')
row("MTM1 a `mutable` method through a map's element let through (AQ620, _method_call)", 'pyco-script/src/semantic/semantic_calls.cpp',
    'if (mutable_method && _map_index_suffix(checker, context, node, index) != 0)', 'if (mutable_method && _map_index_suffix(checker, context, node, index) != 0 && false)')
row("MWO1 an interface slot within an optional marked from any reference (AQ619, _field_target)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '(*within && _is_mutable(from));', '*within;', flagged=True, suite_name='bytecode')
row("MWO2 the mark not passed on through the optional's payload (AQ619, _field_target)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'bool marked = _is_marked(verifier, record, from) || ', 'bool marked = ', suite_name='bytecode')
row("MSA1 a made span's source not held apart from the references into it (AQ624, _check_span_slots)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    if (meets)\n                    {\n                        return _rejected(verifier, rule_t::argument_overlap, index, at);', '                    if (meets && false)\n                    {\n                        return _rejected(verifier, rule_t::argument_overlap, index, at);', flagged=True, suite_name='bytecode')
row("MSA2 its own pin met by the asking (AQ624, _source_meets)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '            if (!_pin_span(verifier, record, made[which], -1))\n            {\n                return false;\n            }\n            *meets = _meets_pin(verifier, record, place.root, place.offset, place.size, !writable);\n', '            *meets = _meets_pin(verifier, record, place.root, place.offset, place.size, !writable);\n            if (!_pin_span(verifier, record, made[which], -1))\n            {\n                return false;\n            }\n', flagged=True, suite_name='bytecode')
row("MSA3 a written span's source asked as a read one's (AQ624, _source_meets)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '*meets = _meets_pin(verifier, record, place.root, place.offset, place.size, !writable);', '*meets = _meets_pin(verifier, record, place.root, place.offset, place.size, writable || true);', flagged=True, suite_name='bytecode')
row("KCH1 `??` taken as one that may write, so a map's string key is copied before it (_changes_nothing)", 'pyco-script/src/ir/builder.cpp',
    '            case node_kind_t::shift:\n            case node_kind_t::fallback:\n', '            case node_kind_t::shift:\n', suite_name='codegen')
row("KCH2 an `if ... then ... else` taken as one that may write (_changes_nothing)", 'pyco-script/src/ir/builder.cpp',
    '            case node_kind_t::fallback:\n            case node_kind_t::ternary:\n', '            case node_kind_t::fallback:\n', suite_name='codegen')
row("KCH3 an operator's operands not asked, so a key a call among them writes is read after it (_changes_nothing)", 'pyco-script/src/ir/builder.cpp',
    '                for (uint32_t index = 0; index < _count(builder, node); index++)\n                {\n                    if (!_changes_nothing(builder, _child(builder, node, index)))\n',
    '                for (uint32_t index = 0; index < _count(builder, node); index++)\n                {\n                    if (!_changes_nothing(builder, _child(builder, node, index)) && false)\n', suite_name='codegen')
RETIRED["IF218"] = "moot since AQ619: a `mutable` member's write within an optional is told by its target's mark, and no root is read"
row("BU19 each target assigned as its value is", 'pyco-script/src/ir/builder.cpp',
    '                    _push_value(builder, _child(builder, expressions, index), count > 1, index < targets ? _child(builder, names, index) : 0);\n                }\n',
    '                    _push_value(builder, _child(builder, expressions, index), count > 1, index < targets ? _child(builder, names, index) : 0);\n                    if (index < targets)\n                    {\n                        _assign(builder, _child(builder, names, index), core::at(&builder->targets, first + index), core::at(&builder->scratch, base + index), core::at(&builder->places, places + index));\n                    }\n                }\n', suite_name="ir", rewritten=True)
row("OPT1 a step's optional not sent with a run (AQ608, _optional_step)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '            _owned(checker, checker->owner, _owned_t::stepped, value.type._value); // its type, which no node of its own records\n', '')

# ---- a refusal as a `?.` step's path grows (AQ646) ----

row("QST1 a `?.` step's field asked of a place a refusal left with no type (AQ646, _optional_step)", 'pyco-script/src/ir/builder.cpp',
    '                _place_t value = _optional_value(builder, reached);\n                if (_stopped(builder))\n', '                _place_t value = _optional_value(builder, reached);\n                if (_stopped(builder) && false)\n', flagged=True, suite_name='ir', preset='sanitize')
row("QST2 a container's method through `?.` on a place with no type (AQ646, _optional_step)", 'pyco-script/src/ir/builder.cpp',
    ' : _optional_value(builder, reached);\n                if (_stopped(builder))\n', ' : _optional_value(builder, reached);\n                if (_stopped(builder) && false)\n', flagged=True, suite_name='ir', preset='sanitize')
row("QST3 a string's method through `?.` on a place with no type (AQ646, _optional_step)", 'pyco-script/src/ir/builder.cpp',
    '                _place_t value = _optional_value(builder, optional);\n                if (_stopped(builder))\n', '                _place_t value = _optional_value(builder, optional);\n                if (_stopped(builder) && false)\n', flagged=True, suite_name='ir', preset='sanitize')
row("QST4 a method through `?.` on its value's copy with no type (AQ646, _optional_step)", 'pyco-script/src/ir/builder.cpp',
    '                        value = _step_taken(builder, reached, &some, range);\n                        if (_stopped(builder))\n', '                        value = _step_taken(builder, reached, &some, range);\n                        if (_stopped(builder) && false)\n', flagged=True, suite_name='ir', preset='sanitize')

# ---- a refusal among a path's indexes (AQ647) ----

row("IDX1 a path's indexes said to stand once one was refused, so a compound write reads past them (AQ647, _path_indexes)", 'pyco-script/src/ir/builder.cpp',
    '            return !_stopped(builder);\n        }\n\n        // A target\'s place', '            return true;\n        }\n\n        // A target\'s place', flagged=True, suite_name='ir', preset='sanitize')

# ---- a constant beside a construct beyond this version (AQ648) ----

row("UNS1 a constant run beside a construct this version doesn't support (AQ648, _run_constant)", 'pyco-script/src/semantic/constants.cpp',
    'checker->fold_limited || _beyond_subset(checker) ||', 'checker->fold_limited || (_beyond_subset(checker) && false) ||', flagged=True, suite_name='api')
row("UNS2 a run's fault hidden by what else the program is (AQ577, AQ648, check)", 'pyco-script/src/semantic/declarations.cpp',
    '            if (checker.run_faulted)\n', '            if (checker.run_faulted && model->feature == feature_t::none && !diagnostics::has_errors(diagnostics))\n', suite_name='semantic')
