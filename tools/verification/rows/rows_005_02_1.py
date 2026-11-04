# 005-02-1's rows: 01-3's carried (rows_005_01_3.py, its own chain before it), seven of them rewritten for the code
# 02-1 moved, then methods' own (plans/005-data 02 R1-R3, R8, R11, R13): the checker's (MD), the IR's (MI), the
# generator's (MG). 01's lost catches (IQ10, BF1, FQ1) are their own rows, carried, caught again by 02-1's cases.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_01_3.py"), encoding="utf-8").read(), globals())

SD = "pyco-script/src/semantic/declarations.cpp"
SK = "pyco-script/src/semantic/semantic_calls.cpp"
SB = "pyco-script/src/semantic/bodies.cpp"
SU = "pyco-script/src/semantic/uses.cpp"
IR = "pyco-script/src/ir/builder.cpp"
GG = "tests/generator/generator.cpp"
FZ = "tests/spec/bytecode_fuzz.cpp"

# ---- carried rows rewritten: 02-1 moved the code they edit ----
row("B30 a conversion as a call (R2)", SB,
    "(resolution == resolution_t::call || resolution == resolution_t::method_call || resolution == resolution_t::built_in_call)",
    "(resolution == resolution_t::call || resolution == resolution_t::method_call || resolution == resolution_t::built_in_call || resolution == resolution_t::conversion)", rewritten=True)
row("B72 a method's arguments unchecked", SK,
    "            for (uint32_t written = 0; written < count; written++)\n",
    "            for (uint32_t written = 0; written < (receiver && _reversion ? 0u : count); written++)\n", flagged=True, rewritten=True)
row("B73 a method a field", SK,
    "if (member._value != 0 && _row(checker, member).kind == symbol_kind_t::method)",
    "if (member._value != 0 && _row(checker, member).kind == symbol_kind_t::method && !_reversion)", flagged=True, rewritten=True)
row("W6 a `&mutable` parameter only assigned as unused", SU,
    "if (row.uses == 0 && !(row.mode == parameter_mode_t::mutable_reference && row.writes > 0) && !(row.flags & SYMBOL_RECEIVER) && !_exempt(checker, row))",
    "if (row.uses == 0 && !(row.flags & SYMBOL_RECEIVER) && !_exempt(checker, row))", rewritten=True)
row("E1 no note for a body's name", SB,
    "            _sibling_note(checker, context, name);\n            symbol_t type = _receiver_type(checker, context);",
    "            symbol_t type = _receiver_type(checker, context);", rewritten=True)
row("NM4 every function callable, in the IR", IR, ".callable = module == 0 && !method,", ".callable = !method,", suite_name="codegen", rewritten=True)
row("SX8 E0604's nearest field the last nearest", SD, "            if (distance < *least)\n", "            if (distance <= *least)\n", rewritten=True)
row("SX11 an unused private struct not warned (W0203)", SU,
    "                case symbol_kind_t::function:\n                case symbol_kind_t::structure:\n                case symbol_kind_t::method:\n",
    "                case symbol_kind_t::function:\n                case symbol_kind_t::method:\n", rewritten=True)

# ---- R1: methods in the checker's member table, E0610, E0611, E1708, E0604's nearest member, T.name() ----
row("MD1 two methods of one name accepted", SD,
    "                symbol_t earlier = _member(checker, type, name);\n                if (earlier._value != 0)\n",
    "                symbol_t earlier = _member(checker, type, name);\n                if (earlier._value != 0 && !_reversion)\n", flagged=True)
row("MD2 a method on another module's type", SD,
    "            if (row.kind == symbol_kind_t::structure && row.module == context.module)\n            {\n                _record_symbol(context, type_name, symbol);",
    "            if (row.kind == symbol_kind_t::structure)\n            {\n                _record_symbol(context, type_name, symbol);")
row("MD3 E1708 not reported", SD,
    "                    diagnostics::report(checker->diagnostics, code_t::e1708, head);\n", "")
row("MD4 E0604's nearest member the fields' alone", SD,
    "            for (uint32_t at = method ? *method : 0; at != 0 && kept;)\n", "            for (uint32_t at = method && !_reversion ? *method : 0; at != 0 && kept;)\n", flagged=True)
row("MD5 T.name() with E0607's fix", SK,
    "                diagnostics::note(checker->diagnostics, core::text(\"a type has no functions of its own in this version: a plain function does that\"));\n",
    "                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text(\"the type's default value\"));\n")
row("MD6 a method's body unchecked", SB,
    "                    if (kind != syntax::node_kind_t::function_definition && kind != syntax::node_kind_t::method_definition)\n",
    "                    if (kind != syntax::node_kind_t::function_definition)\n")
row("MD7 a method's signature without its receiver", SD,
    "                if (!core::push(types, receiver.type) || !core::push(modes, receiver.mode))\n",
    "                if (!_reversion && (!core::push(types, receiver.type) || !core::push(modes, receiver.mode)))\n", flagged=True)

# ---- R2, R13: `this`, its writes, and the receiver's ----
row("MD8 a plain method's this written", SB,
    "            if (!(_row(checker, method).flags & SYMBOL_MUTABLE))\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0608",
    "            if (!(_row(checker, method).flags & SYMBOL_MUTABLE) && !_reversion)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0608", flagged=True)
row("MD9 this a constant in a method", SD,
    "            if (context.requires_constant)\n            {\n                // A constant in the method's body",
    "            if (context.requires_constant && !_reversion)\n            {\n                // A constant in the method's body", flagged=True)
row("MD10 a mutable method's receiver unchecked", SK,
    "            if (mutable_method && (variable._value == 0 || !_writable(checker, variable)))\n",
    "            if (mutable_method && !_reversion && (variable._value == 0 || !_writable(checker, variable)))\n", flagged=True)
row("MD11 a mutable receiver a read", SK,
    "                row.uses -= row.uses > 0 ? 1 : 0;\n                row.writes++;\n", "                row.writes += _reversion ? 0u : 1u;\n", flagged=True)
row("MD12 a member's local not E0614", SB,
    "            if (type._value == 0 || _member(checker, type, row.name)._value == 0)\n            {\n                return;\n            }\n            source::range_t range = _range(context, name_node);\n            diagnostics::report(checker->diagnostics, code_t::e0614",
    "            if (type._value == 0 || _member(checker, type, row.name)._value == 0 || _reversion)\n            {\n                return;\n            }\n            source::range_t range = _range(context, name_node);\n            diagnostics::report(checker->diagnostics, code_t::e0614", flagged=True)
row("MD13 a bare member without E0202's note", SB,
    "            if (type._value != 0 && _member(checker, type, name)._value != 0)\n            {\n                // A bare name is never a member",
    "            if (type._value != 0 && _member(checker, type, name)._value != 0 && !_reversion)\n            {\n                // A bare name is never a member", flagged=True)
row("MD14 this reported W0501", SU,
    "&& !(row.flags & SYMBOL_RECEIVER) && !_exempt(checker, row))", "&& !_exempt(checker, row))")
row("MD15 an unused private method not warned (W0203)", SU,
    "                case symbol_kind_t::structure:\n                case symbol_kind_t::method:\n                    if (!core::at(&reached, symbol)",
    "                case symbol_kind_t::structure:\n                    if (!core::at(&reached, symbol)")

# ---- R3: the receiver's held path ----
row("MD16 a receiver never held", SK,
    "            if (receiver && receiver->variable._value != 0)\n",
    "            if (receiver && receiver->variable._value != 0 && !_reversion)\n", flagged=True)
row("MD17 a plain receiver not held", SK,
    "            if (receiver && receiver->variable._value != 0)\n",
    "            if (receiver && receiver->variable._value != 0 && (receiver->mutable_reference || !_reversion))\n", flagged=True)

# ---- R2 in the IR: the receiver its parameter 0, the declaration's slot kept from it ----
row("MI1 a method's parameters read from its first node", IR,
    "semantic::symbol_t symbol = index < receiver ? semantic::symbol_t{function->symbol._value + 1} : _symbol(builder, _child(builder, parameters, index - receiver));",
    "semantic::symbol_t symbol = index < receiver && !_reversion ? semantic::symbol_t{function->symbol._value + 1} : _symbol(builder, _child(builder, parameters, index - receiver));",
    flagged=True, suite_name="ir")
row("MI2 a declaration's slot given to its receiver's call", IR,
    "                builder->destination = _no_place(builder);\n                _place_t receiver = _prefix_place(builder, node, end - 2);\n",
    "                _place_t receiver = _prefix_place(builder, node, end - 2);\n", suite_name="ir")
# MI3, a method host-callable, waits for 02-2: a struct's receiver is a struct parameter, which 01's R10 keeps from
# every host whatever `callable` says, so only a distinct scalar's method can show it.

# ---- R9: the generator's methods ----
row("MG1 the generator's methods never drawn", GG,
    "            if (_has(state, FEATURE_METHODS) && module == 0 && _structures_here(state) && _below(state, 3) == 0)\n",
    "            if (_has(state, FEATURE_METHODS) && module == 0 && _structures_here(state) && _below(state, 3) == 0 && !_reversion)\n", flagged=True, suite_name="generator")

# ---- 02-1b: AQ89, a slice after a value ----
row("AQ89a a slice suffix an error unreported", SK,
    "                case syntax::node_kind_t::bracket:\n                case syntax::node_kind_t::slice:\n",
    "                case syntax::node_kind_t::bracket:\n")
row("AQ89b a slice's bounds unchecked", SK,
    " || kind == syntax::node_kind_t::bracket || kind == syntax::node_kind_t::slice ? syntax::child_count", " || kind == syntax::node_kind_t::bracket ? syntax::child_count")
