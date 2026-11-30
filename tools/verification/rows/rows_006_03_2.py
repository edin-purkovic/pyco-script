# 006-03-2's rows: 006-03-1's (rows_006_03_1.py, its chain before it), then 03-2's own: generic types (plans/
# 006-abstraction 03 R8, R13, R14), AQ463, and AQ464 (03-1's code, fixed here).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_03_1.py"), encoding="utf-8").read(), globals())

SB2 = 'pyco-script/src/semantic/bodies.cpp'
GE2 = 'pyco-script/src/semantic/generics.cpp'

row("GF30 an instance's hidden list's refusal not the compile's (AQ464)", SB2,
    '            if (diagnostics::out_of_memory(&reports))\n            {\n                _refused(checker);\n            }',
    '            if (diagnostics::out_of_memory(&reports) && false)\n            {\n                _refused(checker);\n            }', suite_name='spec')

# ---- the rows 03-2's edits left without their text, each the same edit on the line as it now stands ----
SC2 = 'pyco-script/src/semantic/semantic_calls.cpp'
SD2 = 'pyco-script/src/semantic/declarations.cpp'
SU2 = 'pyco-script/src/semantic/uses.cpp'
CO2 = 'pyco-script/src/semantic/constants.cpp'
SX2 = 'pyco-script/src/semantic/expressions.cpp'

# S51: a call in a constant reported as something else than compile_time_calls (a bracket no longer `generics`, R14).
row("S51 a call in a constant a type argument's", SC2,
    '            if (called)\n            {\n                uint32_t call =',
    '            if (called && suffix_kind == syntax::node_kind_t::bracket)\n            {\n                uint32_t call =', suite_name='semantic', rewritten=True)
# B74: a bracket on a function of none in a constant read as a value's.
row("B74 a function's type arguments a call in a constant's", SC2,
    '                if ((suffix_kind != syntax::node_kind_t::arguments && suffix_kind != syntax::node_kind_t::bracket) || '
    '((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && !called))',
    '                if (suffix_kind != syntax::node_kind_t::arguments || ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && !called))',
    rewritten=True)
row("MD1 two methods of one name accepted", SD2,
    '                earlier = earlier._value == 0 && generic_type ? _member(checker, _own_instance_of(checker, type), name) : earlier;\n'
    '                if (earlier._value != 0)\n',
    '                earlier = earlier._value == 0 && generic_type ? _member(checker, _own_instance_of(checker, type), name) : earlier;\n'
    '                if (earlier._value != 0 && !_reversion)\n', flagged=True, rewritten=True)
row("MD2 a method on another module's type", SD2,
    '            if ((row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration || '
    'row.kind == symbol_kind_t::generic_type) && row.module == context.module)\n            {\n                _record_symbol(context, type_name, symbol);',
    '            if (row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration || '
    'row.kind == symbol_kind_t::generic_type)\n            {\n                _record_symbol(context, type_name, symbol);', rewritten=True)
row('TD18 an unused alias or distinct type not warned (W0203)', SU2,
    '                case symbol_kind_t::alias:\n                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::enumeration:\n'
    '                case symbol_kind_t::interface_type:\n                case symbol_kind_t::generic_type:\n                    if (!core::at(&reached, symbol)',
    '                case symbol_kind_t::enumeration:\n                case symbol_kind_t::interface_type:\n                case symbol_kind_t::generic_type:\n'
    '                    if (!core::at(&reached, symbol)', suite_name='semantic', rewritten=True)
row('EU14 an unused enum not warned of', SU2,
    '                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::enumeration:\n                case symbol_kind_t::interface_type:\n'
    '                case symbol_kind_t::generic_type:\n                    if (!core::at(&reached, symbol)',
    '                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::interface_type:\n                case symbol_kind_t::generic_type:\n'
    '                    if (!core::at(&reached, symbol)', suite_name='semantic', rewritten=True)
row("EU16 an enum's use never a definition's", SD2,
    'row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::interface_type ||\n',
    'row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::interface_type ||\n',
    suite_name='semantic', rewritten=True)
row('IF202 a field without a default in error again (R10, AQ428)', CO2,
    '            bool lacking = node == 0 && value._value == 0 && (mentions_parameter(&checker->model->types, row.type) || _lacks_default(checker, row.type));',
    '            bool lacking = false;', rewritten=True)
row('AQ446 a struct literal made a constant past a refusal', SX2,
    "            // A field whose type mentions a type parameter has no constant default in its generic's own code (03 R3),\n            // only the default its instance's type has: it fails only where its parameter lacks `defaulted` (R7).\n            core::array_t<symbol_t> lacking = {.allocator = checker->allocator};\n            bool open_defaults = false;\n            for (uint32_t index = 0; index < fields && !checker->refused; index++)\n            {\n                symbol_t field = {structure._value + 1 + index};\n                const symbol_row_t &row = _row(checker, field);\n                if (!core::at(&given, index))\n                {\n                    bool none = !(row.flags & SYMBOL_ERRONEOUS) && row.value._value == 0;\n                    if (none && !core::push(&lacking, field))\n                    {\n                        _refused(checker);\n                    }\n                    bool open = none && mentions_parameter(&checker->model->types, row.type);\n                    open_defaults = open_defaults || open;\n                    failed = failed || (row.flags & SYMBOL_ERRONEOUS) || (row.value._value == 0 && !open);\n                    core::at(&values, index) = row.value;\n                }\n            }\n            if (lacking.count > 0 && _no_default(checker, type, _range(context, node), {.data = lacking.data, .count = lacking.count}))\n            {\n                failed = failed || open_defaults;\n            }\n            core::destroy(&lacking);\n            // A refusal on either loop's way leaves fields unvisited, so the literal fails, and it is a constant only\n            // when every field's value is one, counted after both (AQ446: a refusal left members of no value in a\n            // constant, which `==` then folded).\n            failed = failed || checker->refused;\n            bool constant = !failed;\n            for (uint32_t index = 0; index < fields && constant; index++)\n            {\n                constant = core::at(&values, index)._value != 0;\n            }\n",
    "            // A field whose type mentions a type parameter has no constant default in its generic's own code (03 R3),\n            // only the default its instance's type has: it fails only where its parameter lacks `defaulted` (R7).\n            bool constant = !failed;\n            core::array_t<symbol_t> lacking = {.allocator = checker->allocator};\n            bool open_defaults = false;\n            for (uint32_t index = 0; index < fields && !checker->refused; index++)\n            {\n                symbol_t field = {structure._value + 1 + index};\n                const symbol_row_t &row = _row(checker, field);\n                if (!core::at(&given, index))\n                {\n                    bool none = !(row.flags & SYMBOL_ERRONEOUS) && row.value._value == 0;\n                    if (none && !core::push(&lacking, field))\n                    {\n                        _refused(checker);\n                    }\n                    bool open = none && mentions_parameter(&checker->model->types, row.type);\n                    open_defaults = open_defaults || open;\n                    failed = failed || (row.flags & SYMBOL_ERRONEOUS) || (row.value._value == 0 && !open);\n                    core::at(&values, index) = row.value;\n                }\n                constant = constant && core::at(&values, index)._value != 0;\n            }\n            if (lacking.count > 0 && _no_default(checker, type, _range(context, node), {.data = lacking.data, .count = lacking.count}))\n            {\n                failed = failed || open_defaults;\n            }\n            core::destroy(&lacking);\n", suite_name='semantic', rewritten=True)

# ---- 03-2's own ----
row("GY1 a generic's call with its type arguments in a constant a value's call (E0521)", SC2,
    '((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && !called))',
    '((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && (!called || true)))', suite_name='semantic')
row("GY2 a generic in a constant a type needs read by its flag alone (E1405)", SC2,
    '            bool generic = _written_generic(checker, callee.symbol);\n',
    '            bool generic = _written_generic(checker, callee.symbol) && (_row(checker, callee.symbol).flags & SYMBOL_GENERIC) != 0;\n', suite_name='semantic')
row("GY3 a written instance's arguments not held to their constraints (E1403)", SX2,
    '                failed = same(arguments.data[place], TYPE_ERROR) || !_meets_constraints(checker, context, arguments.data[place], {row.first_field + place}, _range(context, written));',
    '                failed = same(arguments.data[place], TYPE_ERROR) || (!_meets_constraints(checker, context, arguments.data[place], {row.first_field + place}, _range(context, written)) && false);')
row("GY4 a generic type bare where a type is needed not reported (E1406)", SX2,
    '                    diagnostics::report(checker->diagnostics, code_t::e1406, range); // `span`, `optional` or `stack` alone, its arguments unsaid (14)',
    '                    type = TYPE_ERROR; // `span`, `optional` or `stack` alone, its arguments unsaid (14)')
row("GY5 a method's head not held to restate its type's parameters (E1407)", SD2,
    '            if (restated)\n            {\n                return true;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e1407, head);',
    '            if (restated || list == 0)\n            {\n                return true;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e1407, head);')
row("GY6 a generic's own instance no node of the walks by shape (a generic holding itself)", SD2,
    '            if ((row.flags & SYMBOL_INSTANCE) && !_is_own_instance(checker, index))',
    '            if (row.flags & SYMBOL_INSTANCE)')
row("GY7 a written instance's arguments not reached by shape (a struct through an instance)", SD2,
    '                            if (offset != UINT32_MAX)',
    '                            if (offset != UINT32_MAX && false)')
row("GY8 every parameter held by value (a struct through an instance's array)", SD2,
    '                            checker->shape_offsets.data[generic.first_field + place] = held.data[place] ? 0 : UINT32_MAX;',
    '                            checker->shape_offsets.data[generic.first_field + place] = held.data[place] || true ? 0 : UINT32_MAX;')
row("GY9 a parameter's offset without its record's levels (depth by shape)", SD2,
    '                    offset = offset == UINT32_MAX || reach.added + level > offset ? reach.added + level : offset;',
    '                    offset = offset == UINT32_MAX || reach.added + level * 0 > offset ? reach.added + level * 0 : offset;')
# GY10 rewritten (trial032: not caught on debug, its edge to an instance past the walk's arrays an unchecked read):
# the opened instance's fields left out of the edges, so a record holding an instance is laid out before what it holds.
row("GY10 a held instance not opened where it is laid out", SD2,
    '                        kept = (opened.flags & SYMBOL_ERRONEOUS) || core::push(pending, opened.type);',
    '                        kept = (opened.flags & SYMBOL_ERRONEOUS) || true;')
row("GY11 a generic holding itself left sound", SD2,
    '                    _row(checker, _row(checker, structure).target).flags |= SYMBOL_ERRONEOUS; // every instance of it is (03 R8)',
    '                    _row(checker, _row(checker, structure).target).flags |= 0u; // every instance of it is (03 R8)')
row("GY12 an instance's fields' uses not its generic's (W0203)", SD2,
    '            if (from._value != 0 && (_row(checker, from).flags & SYMBOL_INSTANCE) && _row(checker, _row(checker, from).target).kind == symbol_kind_t::generic_type)',
    '            if (from._value != 0 && (_row(checker, from).flags & SYMBOL_INSTANCE) && _row(checker, _row(checker, from).target).kind == symbol_kind_t::generic_type && false)')
row("GY13 a resolved field's type default depended on by its syntax alone", CO2,
    '                else if (!quiet && _node_declared(checker, {constant._value | _TYPE_NODE}).state == _resolution_state_t::resolved)',
    '                else if (!quiet && _node_declared(checker, {constant._value | _TYPE_NODE}).state == _resolution_state_t::resolved && false)')
row("GY14 an instance's written default checked again, not its generic's copied", GE2,
    '                    if (_default_node(checker, own_field) != 0)',
    '                    if (_default_node(checker, own_field) != 0 && false)')
row("GY15 a named type given type arguments an unknown name (E1405)", SX2,
    '                else if (row.kind == symbol_kind_t::built_in_type || row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::alias ||\n',
    '                else if (row.kind == symbol_kind_t::built_in_type || (row.kind == symbol_kind_t::structure && false) || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::alias ||\n')
row("GY16 an instance's function named as its generic", 'pyco-script/src/ir/builder.cpp',
    '                else if ((row.flags & semantic::SYMBOL_INSTANCE) != 0)',
    '                else if ((row.flags & semantic::SYMBOL_INSTANCE) != 0 && false)', suite_name='codegen')
row("GY17 the oracle's generics check passing every program (X7)", 'tests/generator/oracle.cpp',
    '    if (program->generic_pairs.count == 0)',
    '    if (program->generic_pairs.count == 0 || true)', suite_name='generator')
row("GY18 the generics part not counted in the census", 'tests/generator/generator.cpp',
    '                _count(state, _GENERIC_KINDS[state->reach_generic].construct);',
    '                PYCO_SCRIPT_UNUSED(_GENERIC_KINDS[state->reach_generic].construct);', suite_name='generator')
# SX4, FX31: their lines gained the own instance's generic in error, and a shape item's generic (03 R8).
row("SX4 a cycle's structs not in error", SD2,
    "                _row(checker, structure).flags |= SYMBOL_ERRONEOUS;\n                if (_is_own_instance(checker, structure._value))\n                {\n"
    "                    _row(checker, _row(checker, structure).target).flags |= SYMBOL_ERRONEOUS; // every instance of it is (03 R8)\n                }\n"
    "                for (uint32_t field = from; field < from + count; field++)\n                {\n                    _row(checker, {field}).flags |= SYMBOL_ERRONEOUS;\n                }\n",
    "                PYCO_SCRIPT_UNUSED(count);\n", rewritten=True)
row("FX31 a fixed array adding no depth by its shape (R34's assert)", SD2,
    '                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 1), .added = item.added + 1, .generic = item.generic});',
    '                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 1), .added = item.added, .generic = item.generic});', rewritten=True)
row("GY19 a generic's 256 parameters left to its instances (E9910, AQ463)", SD2,
    '            if ((_row(checker, function).flags & SYMBOL_GENERIC) && types->count > 255)',
    '            if ((_row(checker, function).flags & SYMBOL_GENERIC) && types->count > 255 && false)')
# ---- 006-03-2b: AQ467 and AQ468 ----
row("GY20 an instance satisfying an interface by its generic's methods (AQ467)", SX2,
    '                method = _instance_member(checker, given, method, range);',
    '                method = _instance_member(checker, given, method, range)._value != 0 ? method : method;')
row("GY21 an instance's table holding its generic's methods (AQ467)", SD2,
    '                method = _instance_member(checker, held.type, method, _range(context, node));',
    '                method = _instance_member(checker, held.type, method, _range(context, node))._value != 0 ? method : method;', suite_name='codegen')
row("GY22 a conversion in a generic's body kept for the builder (AQ467)", SX2,
    '            if (!mentions_parameter(types, operand->type))\n            {\n                _record_conversion(checker, context, node, *operand, target);',
    '            if (!mentions_parameter(types, operand->type) || true)\n            {\n                _record_conversion(checker, context, node, *operand, target);', suite_name='codegen')
row("GY23 an instance laid out only where a record holds it (AQ468)", SD2,
    '            if (checker->instances_laid_out)\n            {\n                PYCO_SCRIPT_UNUSED(_instance_layout(checker, instance, &checker->layouts));',
    '            if (checker->instances_laid_out && false)\n            {\n                PYCO_SCRIPT_UNUSED(_instance_layout(checker, instance, &checker->layouts));')
row("GY24 an instance made before the records were laid out left unjudged (AQ468)", SD2,
    '                if (kind == symbol_kind_t::structure || kind == symbol_kind_t::enumeration)\n                {\n                    PYCO_SCRIPT_UNUSED(_instance_layout(checker, made, &checker->layouts));',
    '                if ((kind == symbol_kind_t::structure || kind == symbol_kind_t::enumeration) && false)\n                {\n                    PYCO_SCRIPT_UNUSED(_instance_layout(checker, made, &checker->layouts));')

# ---- 006-03-2c: AQ470, a captures slot's kind without its name in the disassembler ----
row("GY25 a captures slot disassembled by another kind's name (AQ470)", 'pyco-script/src/bytecode/disassembler.cpp',
    'static const char *const KINDS[] = {"memory", "parameter", "result", "captures"};',
    'static const char *const KINDS[] = {"memory", "parameter", "result", "result"};', suite_name='bytecode')
