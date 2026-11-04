# 005-02-2's rows: 02-1's carried (rows_005_02_1.py, its own chain before it), then type definitions' own (plans/005-data
# 02 R4, R4a, R5-R9): the checker's (TD), the IR's (TI), the runner's writer (DW), the generator's (TG).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_02_1.py"), encoding="utf-8").read(), globals())

ST = "pyco-script/src/semantic/types.cpp"
SD = "pyco-script/src/semantic/declarations.cpp"
SE = "pyco-script/src/semantic/expressions.cpp"
SK = "pyco-script/src/semantic/semantic_calls.cpp"
SB = "pyco-script/src/semantic/bodies.cpp"
SU = "pyco-script/src/semantic/uses.cpp"
IR = "pyco-script/src/ir/builder.cpp"
EX = "tests/spec/expectations.cpp"
GG = "tests/generator/generator.cpp"

# ---- R4: the representation, which every site asks for ----
row("TD1 an operator's site takes a distinct type for its representation unasked", SE,
    "            type_t scalar = representation(&checker->model->types, type);\n            if (!is_numeric(&checker->model->types, scalar))",
    "            type_t scalar = type;\n            if (!is_numeric(&checker->model->types, scalar))")
row("TD2 a distinct of a distinct's representation its base", ST,
    "            while (is_distinct(table, type))\n            {\n                type = distinct_base(table, type);\n            }",
    "            if (is_distinct(table, type))\n            {\n                type = distinct_base(table, type);\n            }")
row("TD3 a conversion of a distinct type to any type", SK,
    "            diagnostics::report(checker->diagnostics, code_t::e0310, call);\n            type_t distinct = is_distinct(types, operand.type) ? operand.type : target;",
    "            if (_reversion)\n            {\n                return {.type = target, .value = operand.value};\n            }\n            diagnostics::report(checker->diagnostics, code_t::e0310, call);\n            type_t distinct = is_distinct(types, operand.type) ? operand.type : target;", flagged=True)
row("TD4 an untyped constant beside a distinct value not adapting", SE,
    "            type_t written = target;\n            target = representation(&checker->model->types, target);",
    "            type_t written = target;\n            target = _reversion ? target : representation(&checker->model->types, target);", flagged=True)
row("TD5 a deliberate conversion of a distinct type by the base's table", SK,
    "            // other pairing E0310 (005/02 R4).\n            if (is_distinct(&checker->model->types, target) || is_distinct(&checker->model->types, operand.type))\n",
    "            // other pairing E0310 (005/02 R4).\n            if (!_reversion && (is_distinct(&checker->model->types, target) || is_distinct(&checker->model->types, operand.type)))\n", flagged=True)
row("TD6 a distinct struct's base's methods found", SD,
    "                return own._value != 0 ? own : (is_structure(types, base) ? _field(checker, _structure_of(checker, base), name) : symbol_t{0});",
    "                return own._value != 0 ? own : (is_structure(types, base) ? _member(checker, _structure_of(checker, base), name) : symbol_t{0});")
# ---- R4a: a conversion where a rule names a type or a family ----
row("TD7 a distinct range bound taken as an integer", SB,
    "            bool integers = ((!is_distinct(types, left.operand.type) && is_integer(types, left.operand.type)) || same(left.operand.type, TYPE_UNTYPED_INTEGER)) &&\n"
    "                            ((!is_distinct(types, right.operand.type) && is_integer(types, right.operand.type)) || same(right.operand.type, TYPE_UNTYPED_INTEGER));",
    "            bool integers = (is_integer(types, representation(types, left.operand.type)) || same(left.operand.type, TYPE_UNTYPED_INTEGER)) &&\n"
    "                            (is_integer(types, representation(types, right.operand.type)) || same(right.operand.type, TYPE_UNTYPED_INTEGER));")
row("TD8 a shift's built-in count beside a distinct value", SE,
    "            if (typed_count && (is_distinct(types, type) || is_distinct(types, count.operand.type)) && !same(type, count.operand.type))",
    "            if (typed_count && !_reversion && (is_distinct(types, type) || is_distinct(types, count.operand.type)) && !same(type, count.operand.type))", flagged=True)
row("TD9 a rotation's built-in count beside a distinct value", SK,
    "                if ((distinct || is_distinct(types, count_type)) && !same(count_type, type))",
    "                if ((distinct || is_distinct(types, count_type)) && !same(count_type, type) && !_reversion)", flagged=True)
row("TD10 a distinct condition without its conversion's fix", SE,
    "            if (same(scalar, TYPE_BOOL) && !same(operand.type, TYPE_BOOL))\n            {",
    "            if (same(scalar, TYPE_BOOL) && !same(operand.type, TYPE_BOOL) && !_reversion)\n            {", flagged=True)
row("TD11 a distinct `bool`'s logic beside a `bool`", SE,
    "            if (truths && !same(left.operand.type, right.operand.type))\n            {",
    "            if (truths && !same(left.operand.type, right.operand.type) && !_reversion)\n            {", flagged=True)
# ---- R5: aliases ----
row("TD12 an alias cycle unreported", SD,
    "                _definition_cycle(checker, from - 1);\n",
    "                if (!_reversion)\n                {\n                    _definition_cycle(checker, from - 1);\n                }\n", flagged=True)
row("TD13 E1601 at the cycle's member met first", SD,
    "                head = core::at(&path, index)._value < head._value ? core::at(&path, index) : head;\n", "")
row("TD14 distinct before a value accepted", SD,
    "                diagnostics::report(checker->diagnostics, code_t::e1602, _range(context, right));\n", "")
row("TD15 a method through an alias", SD,
    "            if (row.kind == symbol_kind_t::alias)\n            {\n                // A method is its type's",
    "            if (row.kind == symbol_kind_t::alias && !_reversion)\n            {\n                // A method is its type's", flagged=True)
row("TD16 a parameter's type named by its target", SK,
    "(type_node != 0 ? core::append(label, _text(checker, _range(defined, type_node))) : append_type_name(label, &checker->model->types, type))",
    "(PYCO_SCRIPT_UNUSED(type_node), append_type_name(label, &checker->model->types, type))")
row("TD17 an exported alias of a private type", SD,
    "                    PYCO_SCRIPT_UNUSED(_public_type(checker, context, right, written));\n",
    "                    PYCO_SCRIPT_UNUSED(right);\n                    PYCO_SCRIPT_UNUSED(written);\n")
row("TD19 an alias of a struct converting no distinct struct (AQ99)", SK,
    "            else if (structure && callee < syntax::child_count(context.tree, node) && _kind(context, syntax::child(context.tree, node, callee)) == syntax::node_kind_t::arguments &&",
    "            else if (kind == symbol_kind_t::structure && callee < syntax::child_count(context.tree, node) && _kind(context, syntax::child(context.tree, node, callee)) == syntax::node_kind_t::arguments &&")
row("TD20 distinct before a qualified constant resolved as a type (AQ100)", SD,
    "                    value = reached_kind == symbol_kind_t::constant || reached_kind == symbol_kind_t::function;",
    "                    value = !_reversion && (reached_kind == symbol_kind_t::constant || reached_kind == symbol_kind_t::function);", flagged=True)
row("TD21 distinct before a call resolved as a type (AQ100)", SD,
    "                    value = _kind(context, syntax::child(context.tree, right, count - 1)) == syntax::node_kind_t::arguments;",
    "                    value = !_reversion && _kind(context, syntax::child(context.tree, right, count - 1)) == syntax::node_kind_t::arguments;", flagged=True)
# ---- R8: warnings ----
row("TD18 an unused alias or distinct type not warned (W0203)", SU,
    "                case symbol_kind_t::alias:\n                case symbol_kind_t::distinct_type:\n                    if (!core::at(&reached, symbol)",
    "                    if (!core::at(&reached, symbol)")
# ---- R6, R2: below the checker ----
row("TI1 the IR given a distinct type", IR,
    "            return type_in(ir, semantic::representation(&model->types, type));",
    "            return type_in(ir, _reversion ? type : semantic::representation(&model->types, type));", flagged=True, suite_name="ir")
row("TI2 a distinct scalar's mutable receiver not written back", IR,
    "                    receiver.written_back = (semantic::symbol(builder->model, method).flags & semantic::SYMBOL_MUTABLE) != 0;",
    "                    receiver.written_back = !_reversion && (semantic::symbol(builder->model, method).flags & semantic::SYMBOL_MUTABLE) != 0;", flagged=True, suite_name="ir")
row("TI3 a conversion's receiver typed as the whole chain", IR,
    "            return recorded._value != 0 ? _lowered(builder->model, builder->ir, recorded) : _type(builder, node);",
    "            PYCO_SCRIPT_UNUSED(recorded);\n            return _type(builder, node);", suite_name="codegen")
row("MI3 a method host-callable", IR,
    "                    .callable = module == 0 && !method, // a method is never a host's to call (005/02 R1)",
    "                    .callable = module == 0 && (!method || _reversion), // a method is never a host's to call (005/02 R1)", flagged=True, suite_name="api")
# ---- the runner's writer (01's R9) ----
row("DW1 a distinct value written as its representation", EX,
    "            while (written && semantic::is_distinct(types, type))\n",
    "            while (written && semantic::is_distinct(types, type) && !_reversion)\n", flagged=True, suite_name="spec")
# ---- R9: the generator ----
row("TG1 the generator's distinct types never drawn", GG,
    "            uint32_t distinct = _defined_here(state) && depth > 0 && _below(state, 10) == 0 ?",
    "            uint32_t distinct = _defined_here(state) && depth > 0 && _below(state, 10) == 0 && !_reversion ?", flagged=True, suite_name="generator")

# ---- carried rows rewritten: 02-2's predicates take the table, and some sites ask for the representation ----
SC = "pyco-script/src/semantic/constants.cpp"
row("S27 E0211's fix machine where it is manual", SC,
    "bool certain = is_scalar(&checker->model->types, representation(&checker->model->types, type)) && is_untyped(&checker->model->types, value.type);", "bool certain = true;", rewritten=True)
row("S28 a typed definition's untyped value not converted", SC,
    "                if (is_untyped(&checker->model->types, operand.type) && is_numeric(&checker->model->types, representation(&checker->model->types, written)))\n                {\n                    operand = _convert(",
    "                if (false)\n                {\n                    operand = _convert(", rewritten=True)
row("S30 an untyped integer not held to its type's range", SE,
    "bool fits = is_integer(&checker->model->types, target) ? core::fits(constant.integer, bit_width(&checker->model->types, target), is_signed(&checker->model->types, target), &bits) : _integer_as_float(constant.integer, same(target, TYPE_FLOAT32) ? 0 : 1, &bits);",
    "bool fits = true;\n                if (is_integer(&checker->model->types, target))\n                {\n                    bits = core::low_bits(constant.integer);\n                }\n                else\n                {\n                    PYCO_SCRIPT_UNUSED(_integer_as_float(constant.integer, same(target, TYPE_FLOAT32) ? 0 : 1, &bits));\n                }", rewritten=True)
row("S31 a float constant taken by an integer type", SE,
    "            else if (is_integer(&checker->model->types, target))\n            {\n                // A float constant is never an integer, even when it is whole (03).",
    "            else if (false)\n            {\n                // A float constant is never an integer, even when it is whole (03).", rewritten=True)
row("S32 E0309 for an operation on an infinite operand", SE,
    "            if (_is_finite(scalar, first) && _is_finite(scalar, second) && !_is_finite(scalar, bits))\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0309, range);",
    "            if (!_is_finite(scalar, bits))\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0309, range);", rewritten=True)
row("S46 a one-type built-in's mismatched argument accepted", SK,
    "if (one_type && (!is_numeric(types, scalar) || (!same(type, TYPE_NONE) && !same(type, written))))", "if (one_type && !is_numeric(types, scalar))", rewritten=True)
row("S48 saturating_convert of an untyped integer clamped the wrong way", SK,
    "_integer_limit(checker, target, !constant.integer.negative, &bits);", "_integer_limit(checker, target, constant.integer.negative, &bits);", rewritten=True)
row("B9 an untyped local left untyped", SB,
    "            if (!is_untyped(&checker->model->types, operand.type))\n            {\n                return operand;\n            }\n            type_t type = same(operand.type, TYPE_UNTYPED_FLOAT)",
    "            if (!is_untyped(&checker->model->types, operand.type) || _reversion)\n            {\n                return operand;\n            }\n            type_t type = same(operand.type, TYPE_UNTYPED_FLOAT)", flagged=True, rewritten=True)
row("B15 E0205's manual fix by machine", SB,
    "            bool certain = !valued || already || (is_scalar(&checker->model->types, representation(&checker->model->types, type)) && untyped);", "            bool certain = true;", rewritten=True)
row("B16 E0205's untyped value not converted", SB,
    "                if (untyped && is_scalar(&checker->model->types, representation(&checker->model->types, type)))\n",
    "                if (untyped && is_scalar(&checker->model->types, representation(&checker->model->types, type)) && !_reversion)\n", flagged=True, rewritten=True)
row("B27 a bool incremented", SB,
    "            if (!is_numeric(&checker->model->types, representation(&checker->model->types, type))) // a distinct number's too\n",
    "            if (!is_numeric(&checker->model->types, representation(&checker->model->types, type)) && !_reversion) // a distinct number's too\n", flagged=True, rewritten=True)
row("B80 untyped arms deaf to their place's type", SE,
    "                type = is_numeric(&checker->model->types, representation(&checker->model->types, expected)) ? expected : (any_float ? TYPE_FLOAT32 : TYPE_INT32);",
    "                type = is_numeric(&checker->model->types, representation(&checker->model->types, expected)) && !_reversion ? expected : (any_float ? TYPE_FLOAT32 : TYPE_INT32);", flagged=True, rewritten=True)
row("T3 a default value not zero", SE,
    "            *value = {.type = type, .value = _typed_value(checker, representation(&checker->model->types, type), 0)};",
    "            *value = {.type = type, .value = _typed_value(checker, representation(&checker->model->types, type), 1)};", rewritten=True)
row("D1 a refused parameter type lost in declare", IR,
    "kept = kept && core::push(&ir->types, _lowered(model, ir, result));", "kept = core::push(&ir->types, _lowered(model, ir, result));", suite_name="ir", rewritten=True)
row("MD2 a method on another module's type", SD,
    "            if ((row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::distinct_type) && row.module == context.module)\n            {\n                _record_symbol(context, type_name, symbol);",
    "            if (row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::distinct_type)\n            {\n                _record_symbol(context, type_name, symbol);", rewritten=True)
row("MD15 an unused private method not warned (W0203)", SU,
    "                case symbol_kind_t::structure:\n                case symbol_kind_t::method:\n                case symbol_kind_t::alias:",
    "                case symbol_kind_t::structure:\n                case symbol_kind_t::alias:", rewritten=True)
row("MI2 a declaration's slot given to its receiver's call", IR,
    "                builder->destination = _no_place(builder);\n                semantic::symbol_t method = _symbol(builder, _child(builder, node, end - 2));\n",
    "                semantic::symbol_t method = _symbol(builder, _child(builder, node, end - 2));\n", suite_name="ir", rewritten=True)
# ---- 02-2c: AQ104, an untyped constant beside a struct left an error unreported (the coverage long run on ec76961) ----
# G1 and G1i rewritten for the line AQ104's fix moved.
row("G1 a chain's folded prefix not kept", SE,
    "            if (left_untyped && left_adapted == _adapted_t::adapted && left.chain != 0)\n",
    "            if (false && left_untyped && left_adapted == _adapted_t::adapted && left.chain != 0)\n", rewritten=True)
row("G1i a chain's folded prefix not kept, the IR suite", SE,
    "            if (left_untyped && left_adapted == _adapted_t::adapted && left.chain != 0)\n",
    "            if (false && left_untyped && left_adapted == _adapted_t::adapted && left.chain != 0)\n", suite_name="ir", rewritten=True)
row("AQ104a the right side's mismatch with a struct an error unreported", SE,
    "            if (right_adapted == _adapted_t::failed)\n",
    "            if (right_adapted != _adapted_t::adapted)\n")
row("AQ104b the left side's mismatch with a struct an error unreported", SE,
    "            if (left_adapted == _adapted_t::failed)\n",
    "            if (left_adapted != _adapted_t::adapted)\n")
