# M5's second cut's rows (plans/007-boundary, AQ685 to AQ693): constants that wait for a type take the one a constant
# would take in their place, an operation on two integers that wait is no float's, and a literal's length waits as its
# elements' type does. A row named as an older one is that rule's where its lines stand now.

EXP = "pyco-script/src/semantic/expressions.cpp"
WAIT = "pyco-script/src/semantic/waiting.cpp"
BODY = "pyco-script/src/semantic/bodies.cpp"
CALL = "pyco-script/src/semantic/semantic_calls.cpp"
PAT = "pyco-script/src/semantic/patterns.cpp"
IRB = "pyco-script/src/ir/builder.cpp"

# ---- older rows where their lines stand now ----
row("S34 E0306 not reported for an untyped divisor", EXP,
    "if (integers && division && right.operand.value._value != 0 && core::is_zero(", "if (integers && division && checker->refused && core::is_zero(")
row("S35 two untyped integers compared in float", EXP,
    "                if (constants && same(left.operand.type, TYPE_UNTYPED_INTEGER) && same(right.operand.type, TYPE_UNTYPED_INTEGER))\n",
    "                if (constants && checker->refused && same(left.operand.type, TYPE_UNTYPED_INTEGER) && same(right.operand.type, TYPE_UNTYPED_INTEGER))\n")
row("S36 two untyped floats compared in float64", EXP,
    "                type_t type = _default_type(checker, joined);\n", "                type_t type = same(joined, TYPE_UNTYPED_FLOAT) ? TYPE_FLOAT64 : _default_type(checker, joined);\n")
row("B9 an untyped local left untyped", BODY,
    "            if (!mentions_untyped(&checker->model->types, operand.type))\n            {\n                return operand;\n            }\n            return _adapt(",
    "            if (!mentions_untyped(&checker->model->types, operand.type) || _reversion)\n            {\n                return operand;\n            }\n            return _adapt(", flagged=True)
row("B80 untyped arms deaf to their place's type", EXP,
    "            return is_numeric(types, operand_representation(types, target)) ? _adapted_t::adapted : _adapted_t::mismatch;\n",
    "            return is_numeric(types, operand_representation(types, target)) && same(target, TYPE_INT32) ? _adapted_t::adapted : _adapted_t::mismatch;\n")
G1 = ("            if (!waits)\n            {\n                _record_prefix(checker, context, side->chain, side->operand.value);\n",
      "            if (!waits)\n            {\n                PYCO_SCRIPT_UNUSED(_record_prefix);\n")
row("G1 a chain's folded prefix not kept", EXP, *G1)
row("G1i a chain's folded prefix not kept, the IR suite", EXP, *G1, suite_name="ir")
row("VCP1 a vector chain's folded constants not recorded for the builder (_vector_arithmetic, AQ687)", EXP,
    "                if (_adapt_side(checker, context, scalar, component) == _adapted_t::failed)\n",
    "                if (_adapt(checker, context, scalar->node, scalar->range, &scalar->operand, component) == _adapted_t::failed)\n", suite_name="ir")
row("BU17 a conversion's trap at its argument", IRB,
    "_suffix_semantic_type(builder, node, arguments), _range(builder, node));\n        }\n\n        // A node's number computed",
    "_suffix_semantic_type(builder, node, arguments), _range(builder, argument));\n        }\n\n        // A node's number computed", suite_name="ir")
row("EI1 an integer converted to an enum unchecked", IRB,
    "                _enumeration_check(builder, value, target, range);\n            }\n            return value;\n        }\n\n        static value_t _conversion(",
    "                if (!_reversion)\n                {\n                    _enumeration_check(builder, value, target, range);\n                }\n            }\n            return value;\n        }\n\n        static value_t _conversion(", flagged=True, suite_name="ir")
row("DA36 untyped constants alone take the first's default (`[1, 2.5]` E0305, R23)", EXP,
    "            return same(waiting, TYPE_NONE) ? TYPE_ERROR : waiting;\n", "            return same(waiting, TYPE_NONE) ? TYPE_ERROR : same(operands.data[0].type, TYPE_ERROR) ? waiting : operands.data[0].type;\n")
row("BY8 an unsigned range counted down without its note (R13)", BODY,
    "if (same(by.type, TYPE_UNTYPED_INTEGER) && by.value._value != 0 && !is_signed(types, type) && _constant(checker, by.value).integer.negative)", "PYCO_SCRIPT_UNUSED(types);\n                if (false)")
row("NNE4 a map's `none` in a place in error blamed (AQ570, _map_literal)", EXP,
    "syntax::child(context.tree, entry, 1), same(expected, TYPE_ERROR) ? TYPE_ERROR : value, true);", "syntax::child(context.tree, entry, 1), same(expected, TYPE_ERROR) ? TYPE_NONE : value, true);")
row("DA7 `none` and a literal not given the root (R22)", CALL,
    "            bool given = typeless && is_distinct(types, target)", "            bool given = typeless && checker->refused && is_distinct(types, target)")
row("GCA1 a literal given to a type of the caller's own parameter checked with no type (AQ611)", CALL,
    "                bool open = _names_open(checker, generic, {.data = bound.data, .count = bound.count}, pattern);\n",
    "                bool open = _names_open(checker, generic, {.data = bound.data, .count = bound.count}, pattern) || mentions_parameter(types, substituted);\n", suite_name="semantic")
# AQ683's rows, whose routine `_waiting_type` is gone: what it did is `_waiting_taken`'s and `_unwrapped`'s.
row("WTC1 waiting constants deaf to a type parameter (_waiting_taken, AQ683)", EXP,
    "            if (is_parameter(types, target))\n            {\n                return _parameter_allows(checker, target, CONSTRAINT_NUMERIC, range) ? _adapted_t::adapted : _adapted_t::failed;",
    "            if (is_parameter(types, target) && checker->refused)\n            {\n                return _parameter_allows(checker, target, CONSTRAINT_NUMERIC, range) ? _adapted_t::adapted : _adapted_t::failed;", suite_name="ir")
row("WTC2 waiting constants given to a type parameter by any constraint (_waiting_taken, AQ683)", EXP,
    "                return _parameter_allows(checker, target, CONSTRAINT_NUMERIC, range) ? _adapted_t::adapted : _adapted_t::failed;",
    "                return checker->refused && !_parameter_allows(checker, target, CONSTRAINT_NUMERIC, range) ? _adapted_t::failed : _adapted_t::adapted;")
row("WTC3 waiting constants given an optional's place without their node (_wrap, AQ683)", EXP,
    "            // What waits is typed at its parts, and a constant's value is the wrapped one's alone.\n            _adapted_t adapted = untyped ? _adapt(checker, context, operand->value._value == 0 ? node : 0,",
    "            // What waits is typed at its parts, and a constant's value is the wrapped one's alone.\n            _adapted_t adapted = untyped ? _adapt(checker, context, 0,", suite_name="ir")
row("WTC4 a constant's elements deaf to a `T` after them (_takes_constants, AQ683)", WAIT,
    "                return !floating && _parameter_has(checker, type, CONSTRAINT_NUMERIC);", "                return floating && _parameter_has(checker, type, CONSTRAINT_NUMERIC);", suite_name="ir")
row("WTC5 a constant's elements given a `T` that takes none (_takes_constants, AQ683)", WAIT,
    "                return !floating && _parameter_has(checker, type, CONSTRAINT_NUMERIC);", "                return !floating;")
row("WTC6 a constant shifted by a `T` left without its type (_shift_step, AQ683)", EXP,
    "count.operand.value._value == 0) && counts)", "count.operand.value._value == 0) && counts && !is_parameter(types, count.operand.type))", suite_name="ir")

# ---- AQ685: what waits, and where it takes its type ----
row("WAI1 an operation on what waits given its default at once (_arithmetic)", EXP,
    "                    return {.type = integers ? TYPE_UNTYPED_INTEGER : TYPE_UNTYPED_FLOAT, .value = {0}};\n",
    "                    type_t own = integers ? TYPE_INT32 : TYPE_FLOAT32;\n                    return left.node != 0 && _adapt_side(checker, context, &left, own) == _adapted_t::adapted && _adapt(checker, context, right.node, right.range, &right.operand, own) == _adapted_t::adapted ? _operand_t{.type = own, .value = {0}} : ERROR_OPERAND;\n", suite_name="ir")
row("WAI2 a chain's constants before what waits not kept (_arithmetic)", EXP,
    "                    if (left.chain != 0 && left.operand.value._value != 0)\n", "                    if (left.chain != 0 && left.operand.value._value != 0 && checker->refused)\n", suite_name="ir")
row("WAI3 what waits, a chain's prefix, given its type at its first operand alone (_adapt_side)", EXP,
    "            side->operand = _typed_chain(checker, context, side->chain, side->operands, target);\n", "            side->operand = _typed_chain(checker, context, side->chain, side->operands > 2 ? 2 : side->operands, target);\n", suite_name="ir")
row("WAI4 a count that waits an int beside a distinct type (_shift_step)", EXP,
    "                type_t taken = is_parameter(types, left.operand.type) || is_distinct(types, left.operand.type) ? left.operand.type : TYPE_INT32;\n",
    "                type_t taken = is_parameter(types, left.operand.type) ? left.operand.type : TYPE_INT32;\n", suite_name="ir")
row("WAI5 two that wait compared each by its own default (_compared)", EXP,
    "                type_t type = _default_type(checker, joined);\n", "                type_t type = _default_type(checker, left.operand.type);\n", suite_name="ir")
row("WAI6 a literal beside a typed one of its own default (_comparison)", EXP,
    "                left.operand = _expression(checker, context, first, TYPE_NONE, !none);\n", "                left.operand = _expression(checker, context, first, TYPE_NONE, none && checker->refused);\n", suite_name="ir")
row("WAI7 a literal's element of its own default (_array_literal)", EXP,
    "syntax::child(context.tree, node, index), given, true);\n", "syntax::child(context.tree, node, index), given, checker->refused);\n", suite_name="ir")
row("WAI8 an arm's literal of its own default (_arm)", EXP,
    "            _operand_t operand = _results_or_value(checker, context, part, expected, true);\n            if (!_is_results(checker, operand.type))\n            {\n                return operand;\n            }\n            bool none",
    "            _operand_t operand = _results_or_value(checker, context, part, expected, checker->refused);\n            if (!_is_results(checker, operand.type))\n            {\n                return operand;\n            }\n            bool none", suite_name="ir")
row("WAI9 a conversion given what waits in its default type (_converted_waiting)", WAIT,
    "            if (_chooses(context, _inside(context, node)))\n", "            if (_chooses(context, _inside(context, node)) && checker->refused)\n", suite_name="ir")
row("WAI10 an arm's operation computed in the conversion's type whatever its kind (_operation_converted)", WAIT,
    "            *own = (floating ? is_float(types, target) : !is_enumeration(types, target) && is_integer(types, target)) ? target : _default_type(checker, operand.type);\n",
    "            *own = (floating ? is_float(types, target) : !is_enumeration(types, target)) ? target : _default_type(checker, operand.type);\n", suite_name="ir")
row("WAI11 an arm's number left in its own type (_expression_step's cast)", IRB,
    "            if (node != builder->uncast && !semantic::same(", "            if (node != builder->uncast && builder->unwrapped == UINT32_MAX && !semantic::same(", suite_name="ir")
row("WAI12 a deliberate conversion given what waits as it is (_deliberate)", CALL,
    "            operand = _settled(checker, context, value_node, operand); // what waits takes its default first (AQ685)\n", "            PYCO_SCRIPT_UNUSED(_settled);\n            PYCO_SCRIPT_UNUSED(value_node);\n", suite_name="ir")
row("WAI13 what waits given its type again at each operand (_typed_chain)", EXP,
    "            for (uint32_t index = next; index < operands && !same(accumulated.type, TYPE_ERROR); index++)\n            {\n                uint32_t part = syntax::child(context.tree, node, index);\n",
    "            for (uint32_t index = next; index < operands && !same(accumulated.type, TYPE_ERROR); index++)\n            {\n                uint32_t part = syntax::child(context.tree, node, index);\n                for (uint32_t before = 0; before < index; before++)\n                {\n                    accumulated.value._value += _recorded(context, syntax::child(context.tree, node, before)).value._value & 0;\n                }\n")

# ---- AQ686: an operation on two integers is no float's ----
row("WAD1 integers that wait divided as floats (_typed_chain)", EXP,
    "                if (integers && !any && !_integers_taken(", "                if (integers && !any && checker->refused && !_integers_taken(")
row("WAD2 integers that wait shifted or inverted for a float (_typed_operation)", EXP,
    "            if (integers && !_integers_taken(checker, target, _range(context, node), false))\n", "            if (integers && checker->refused && !_integers_taken(checker, target, _range(context, node), false))\n")
row("WAD3 a `T`'s division of what waits by `numeric` alone (_integers_taken)", WAIT,
    "                return _parameter_allows(checker, target, CONSTRAINT_INTEGER, range);\n", "                return _parameter_allows(checker, target, CONSTRAINT_NUMERIC, range);\n")
row("WAD4 a float in a chain not seen by the division after it (_typed_chain)", EXP,
    "                integers = integers && same(right.type, TYPE_UNTYPED_INTEGER);\n", "                PYCO_SCRIPT_UNUSED(right);\n")

# ---- AQ690: a literal takes the type its place wraps, and waits in a generic's call ----
GEN = "pyco-script/src/semantic/generics.cpp"
row("LTW1 an array literal deaf to the type its place wraps (_array_literal)", EXP,
    "            expected = _unwrapped(types, expected); // an optional's or a result's value,", "            // an optional's or a result's value,", suite_name="ir")
row("LTW2 a map literal deaf to the type its place wraps (_map_literal)", EXP,
    "            expected = _unwrapped(types, expected); // as an array literal's", "            // as an array literal's", suite_name="ir")
row("LTW3 a parameter bound to a constant's own type (_match)", GEN,
    "                if (mentions_untyped(types, actual))\n", "                if (mentions_untyped(types, actual) && checker->refused)\n", suite_name="ir")
row("LTW4 a map of constants alone gives its parameters nothing (_match_waiting)", GEN,
    "            if (is_map(types, pattern) && is_map(types, actual))\n", "            if (is_map(types, pattern) && is_map(types, actual) && checker->refused)\n", suite_name="ir")
row("LTW5 an array of constants alone gives its parameter nothing (_match_waiting)", GEN,
    "            else if (is_array(types, actual) && (is_array(types, pattern)", "            else if (is_array(types, actual) && checker->refused && (is_array(types, pattern)", suite_name="ir")
row("LTW6 a literal given to a span of a bound parameter deaf to its element (_generic_call)", CALL,
    " : is_span(types, substituted) ? _array_type(checker, span_element(types, substituted)) : substituted;\n", " : substituted;\n", suite_name="ir")
row("LTW7 a literal that waits not given a span's element (_generic_call)", CALL,
    "                    if (mentions_untyped(types, operand.type) && !is_untyped(types, operand.type) &&", "                    if (mentions_untyped(types, operand.type) && checker->refused && !is_untyped(types, operand.type) &&", suite_name="ir")
row("LTW8 a map's typed keys not matched where its values wait (_generic_call)", CALL,
    "                bind(index, pattern, operand.type, argument); // a map's typed keys, where its values wait\n",
    "                if (states.data[index] == 1)\n                {\n                    bind(index, pattern, operand.type, argument);\n                }\n", suite_name="ir")
row("LTW9 a generic's literal given its default before another argument binds (_generic_call)", CALL,
    "                _operand_t operand = _expression(checker, context, inner, expected, open);\n", "                _operand_t operand = _expression(checker, context, inner, expected, open && is_parameter(types, pattern));\n", suite_name="ir")

# ---- AQ691: an array literal's length waits, whatever its elements are ----
row("LTL1 a literal's length settled by a typed element (_array_of)", EXP,
    "            bool waits = !fixed && !is_array(types, expected);\n", "            bool waits = !fixed && !is_array(types, expected) && mentions_untyped(types, element);\n", suite_name="ir")
row("LTL2 a literal whose length waits given to a `[N]T` binds nothing (_match)", GEN,
    "is_array(types, actual) && mentions_untyped(types, actual); // a literal's (AQ691)\n", "is_array(types, actual) && mentions_untyped(types, actual) && checker->refused;\n", suite_name="ir")
row("LTL3 a typed element taken by any element's type (_part_taken)", WAIT,
    "_takes_waiting(checker, target, held, kinds) : same(target, held);\n", "_takes_waiting(checker, target, held, kinds) : !same(target, TYPE_NONE);\n")
row("LTL4 two literals of one length that waits joined as an array (_joined_waiting)", WAIT,
    "                return _literal_type(checker, element);\n", "                return _array_type(checker, element);\n")
row("LTL5 a literal's value made before its length is known (_array_of)", EXP,
    "            bool constant = !failed && !waits;\n", "            bool constant = !failed;\n", suite_name="ir")

# ---- AQ693: a conversion to a distinct type gives a literal the base's type ----
row("DTL1 a literal in an argument to a distinct type left without the base's type (_constant_to_distinct)", CALL,
    "            if (!is_distinct(types, target) || !mentions_untyped(types, operand->type))\n", "            if (!is_distinct(types, target) || !is_untyped(types, operand->type))\n", suite_name="ir")
row("DTL2 a map literal of its own type under a conversion to a distinct one (_conversion)", CALL,
    " || form == syntax::node_kind_t::array_literal || form == syntax::node_kind_t::map_literal;\n            bool given", " || form == syntax::node_kind_t::array_literal;\n            bool given", suite_name="ir")
row("DTL3 a literal no value of a distinct optional's (_conversion)", CALL,
    "            if (given && !same(operand.type, TYPE_ERROR))\n", "            if (given && !same(operand.type, TYPE_ERROR) && !is_optional(types, root))\n", suite_name="ir")
row("DTL4 a literal in parentheses not read as one by a conversion to a distinct type (_conversion)", CALL,
    "            while (_kind(context, plain) == syntax::node_kind_t::parenthesized)\n            {\n                plain = syntax::child(context.tree, plain, 0);\n            }\n            syntax::node_kind_t form",
    "            while (checker->refused && _kind(context, plain) == syntax::node_kind_t::parenthesized)\n            {\n                plain = syntax::child(context.tree, plain, 0);\n            }\n            syntax::node_kind_t form", suite_name="ir")

# ---- the generator's forms of the two (AQ685, AQ687) ----
GEN2 = "tests/generator/generator.cpp"
row("GNW1 no constants that wait beside a value (_waiting)", GEN2,
    "            else if (_has(state, FEATURE_TERNARY) && !ir::same(type, ir::TYPE_BOOL) && _below(state, 16) == 0)\n",
    "            else if (_has(state, FEATURE_TERNARY) && !ir::same(type, ir::TYPE_BOOL) && _below(state, 16) == 16)\n", suite_name="generator")
row("GNW2 no constants before a vector (_vector_statement)", GEN2,
    "            uint32_t chained = _below(state, 6);\n", "            uint32_t chained = 2 + _below(state, 4);\n", suite_name="generator")
row("GNW3 no literal beside a fixed array (_fixed_statement, AQ691)", GEN2,
    "            uint32_t form = _below(state, 8);\n            _write(state, \"{\\n\");\n", "            uint32_t form = _below(state, 7);\n            _write(state, \"{\\n\");\n", suite_name="generator")
