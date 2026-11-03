# 003-06-2's rows: 06-1b's table (rows no test can catch retired by the driver's RETIRED), then 06-2's.

H = "pyco-script/src/core/scalars.h"
F = "pyco-script/src/core/scalars.cpp"
E = "pyco-script/src/core/exact_integer.cpp"
D = "pyco-script/src/semantic/declarations.cpp"
C = "pyco-script/src/semantic/constants.cpp"
X = "pyco-script/src/semantic/expressions.cpp"
K = "pyco-script/src/semantic/calls.cpp"
G = "pyco-script/src/semantic/folding.cpp"
T = "pyco-script/src/semantic/types.cpp"
U = "pyco-script/src/semantic/universe.cpp"
P = "pyco-script/src/semantic/dump.cpp"
L = "pyco-script/src/syntax/lexer.cpp"
Q = "pyco-script/src/syntax/parser.cpp"
R = "pyco-script/src/semantic/resolver.cpp"
SE = "tests/spec/expectations.cpp"
SM = "tests/spec/manifest.cpp"
UZ = "pyco-script/src/semantic/uses.cpp"
RV = "pyco-script/src/semantic/resolver.cpp"

# ---- core: the typed operations (K2) ----

# ---- 003-05-1's core, syntax and source rows, carried until 05-2b changed core (containers.h) and source ----
row("C1 a 64-bit signed add's overflow ignored", H,
    "if (static_cast<int64_t>((static_cast<uint64_t>(first) ^ sum) & (static_cast<uint64_t>(second) ^ sum)) < 0)",
    "if (false && static_cast<int64_t>((static_cast<uint64_t>(first) ^ sum) & (static_cast<uint64_t>(second) ^ sum)) < 0)", suite_name="core")
row("C2 a narrow unsigned add's overflow ignored", H,
    "if ((traits::bits < 64 && sum > traits::maximum) || sum < static_cast<uint64_t>(first))",
    "if (sum < static_cast<uint64_t>(first))", suite_name="core")
row("C3 an unsigned subtract's underflow ignored", H, "                if (second > first)\n", "                if (false)\n", suite_name="core")
row("C4 a negative 64-bit product's bound taken as INT64_MAX", H,
    "uint64_t limit = negative ? (1ull << 63) : static_cast<uint64_t>(INT64_MAX);",
    "uint64_t limit = static_cast<uint64_t>(INT64_MAX);", suite_name="core")
row("C5 MIN / -1 not trapped", H, "if (dividend == traits::minimum && divisor == -1)", "if (false)", suite_name="core")
row("C6 MIN % -1 left to C", H, "                    if (divisor == -1)\n", "                    if (false)\n", suite_name="core")
row("C7 a shift by the width accepted", H,
    "return static_cast<uint64_t>(count) < scalar_traits_t<T>::bits;",
    "return static_cast<uint64_t>(count) <= scalar_traits_t<T>::bits;", suite_name="core")
row("C8 a signed right shift made logical", H,
    "*result = static_cast<T>(value >> static_cast<uint32_t>(count));",
    "*result = static_cast<T>(static_cast<typename scalar_traits_t<T>::unsigned_t>(value) >> static_cast<uint32_t>(count));", suite_name="core")
row("C9 a negative rotation count not turned the other way", H,
    """                int64_t modulo = static_cast<int64_t>(count) % static_cast<int64_t>(traits::bits);
                by = static_cast<uint32_t>(modulo < 0 ? modulo + traits::bits : modulo);
            }
            else
            {
                by = static_cast<uint32_t>(static_cast<uint64_t>(count) % traits::bits);
            }
            unsigned_t bits""",
    """                int64_t modulo = static_cast<int64_t>(count) % static_cast<int64_t>(traits::bits);
                by = static_cast<uint32_t>(modulo < 0 ? -modulo : modulo);
            }
            else
            {
                by = static_cast<uint32_t>(static_cast<uint64_t>(count) % traits::bits);
            }
            unsigned_t bits""", suite_name="core")
row("C10 minimum's -0.0 against 0.0 left to `<`", H,
    "return (bits_of(first) >> (scalar_traits_t<T>::bits - 1)) ? first : second;",
    "return second;", suite_name="core")
row("C11 minimum's second NaN not propagated", H,
    """        T minimum(T first, T second)
        {
            if constexpr (!scalar_traits_t<T>::is_integer)
            {
                if (second != second)""",
    """        T minimum(T first, T second)
        {
            if constexpr (!scalar_traits_t<T>::is_integer)
            {
                if (false)""", suite_name="core")
row("C12 a narrow signed truncation's lower bound made inclusive of the smallest", H,
    "return value > -high - static_cast<From>(1) && value < high;", "return value >= -high && value < high;", suite_name="core")
row("C13 an unsigned truncation's lower bound made 0", H,
    "return value > static_cast<From>(-1) && value < high;", "return value >= static_cast<From>(0) && value < high;", suite_name="core")
row("C14 saturating_convert of NaN not 0", H,
    """            else if constexpr (to_traits::is_integer)
            {
                if (value != value)
                {
                    return 0;
                }""",
    """            else if constexpr (to_traits::is_integer)
            {
                if (false)
                {
                    return 0;
                }""", suite_name="core")
row("C15 bit_cast of a NaN not canonical", H,
    """            if constexpr (!scalar_traits_t<From>::is_integer)
            {
                if (value != value)""",
    """            if constexpr (!scalar_traits_t<From>::is_integer)
            {
                if (false)""", suite_name="core")
row("C16 the remainder's sign dropped", F,
    "result_bits = static_cast<B>(result_bits | static_cast<B>(sign << (width - 1)));", "PYCO_SCRIPT_UNUSED(sign);", suite_name="core")
row("C17 a denormal dividend normalized one bit short", F,
    "dividend_significand = static_cast<B>(dividend_bits << static_cast<uint32_t>(1 - dividend_exponent));",
    "dividend_significand = static_cast<B>(dividend_bits << static_cast<uint32_t>(-dividend_exponent));", suite_name="core")
row("C18 an exact sum's carry out of 128 bits ignored", E,
    "            *carried = high_carried || (carry && sum.high == 0);", "            *carried = false;\n            PYCO_SCRIPT_UNUSED(high_carried);", suite_name="core")
row("C19 an exact product's cross term past 64 bits ignored", E,
    "if (cross_first.high != 0 || cross_second.high != 0)", "if (cross_second.high != 0)", suite_name="core")
row("C20 a negative exact shift right rounded toward zero", E,
    "            if (lost)\n", "            if (false && lost)\n", suite_name="core")
row("C21 -2^128 from ~ accepted", E,
    """            uint128_t magnitude = _add(less, {.low = 1, .high = 0}, &carried);
            if (carried)""",
    """            uint128_t magnitude = _add(less, {.low = 1, .high = 0}, &carried);
            if (false)""", suite_name="core")
row("C22 a signed type's smallest value refused", E,
    "if (value.negative ? magnitude > limit : magnitude >= limit)", "if (magnitude >= limit)", suite_name="core")
row("C23 an exact integer's float tie rounded away from even", E,
    "if (against_half > 0 || (against_half == 0 && (rounded & 1)))", "if (against_half >= 0)", suite_name="core")
row("C24 float32's overflow to an infinity unflagged", E,
    "            if (biased >= 255)\n", "            if (false)\n", suite_name="core")
row("C25 a decimal truncated one digit long", E,
    "int64_t kept_digits = static_cast<int64_t>(digit_count) + (shift < 0 ? shift : 0);",
    "int64_t kept_digits = static_cast<int64_t>(digit_count) + (shift < 0 ? shift + 1 : 0);", suite_name="core")
row("C26 an exact quotient's sign the dividend's alone", E,
    "return exact_integer(quotient, dividend.negative != divisor.negative);", "return exact_integer(quotient, dividend.negative);", suite_name="core")
row("Y1 a keyword after `@` without its name", L,
    "            bool named = !is_keyword || (tokens.count > 0 && kind(tokens.data[tokens.count - 1]) == token_kind_t::at);",
    "            bool named = !is_keyword;\n            PYCO_SCRIPT_UNUSED(tokens);", suite_name="syntax")
row("Y2 a keyword after `@` refused as a name", Q,
    "            if (_kind(parser) != token_kind_t::identifier && !(token_flags(_kind(parser)) & TOKEN_KEYWORD))\n            {\n                return _expected(parser, core::text(\"an annotation's name\"));",
    "            if (_kind(parser) != token_kind_t::identifier)\n            {\n                return token_flags(_kind(parser)) & TOKEN_KEYWORD ? _reserved(parser) : _expected(parser, core::text(\"an annotation's name\"));", suite_name="syntax")
row("Y3 an import's empty list accepted", Q,
    "                for (bool first = true; !parser->skipping && (first || _kind(parser) != token_kind_t::right_brace); first = false)",
    "                for (bool first = false; !parser->skipping && (first || _kind(parser) != token_kind_t::right_brace); first = false)", suite_name="syntax")
row("M47 set_module changing nothing (AJ1)", "pyco-script/src/source/source.cpp",
    "            core::at(&registry->_files, file).module = module;\n",
    "            PYCO_SCRIPT_UNUSED(registry);\n            PYCO_SCRIPT_UNUSED(file);\n            PYCO_SCRIPT_UNUSED(module);\n", suite_name="source")

row("S1 vec3 left out of the universe", U,
    """            {"vec3", symbol_kind_t::unsupported_built_in, TYPE_ERROR, built_in_t::none, feature_t::vectors, SYMBOL_TYPE},\n""", "")
row("S2 a universe name's redefinition not reported", D,
    """            if (core::find(&checker->universe, name))
            {
                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));""",
    """            if (false)
            {
                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));""")
row("S3 a second module-level definition bound over the first", D,
    """            if (earlier)
            {
                const symbol_row_t &other = _row(checker, *earlier);""",
    """            if (false)
            {
                const symbol_row_t &other = _row(checker, *earlier);""")
row("S4 a constant's case not checked", D,
    "            if (constant && !_is_upper_snake_case(name))", "            if (constant && !_is_upper_snake_case(name) && name.length == 0)")
row("S5 `__` not checked", D, """            if (core::find(name, core::text("__"), &doubled))""", """            if (core::find(name, core::text("__"), &doubled) && false)""")
row("S6 an upper-case letter after snake_case's first accepted", D,
    """                if (!(_is_lower(letter) || _is_digit(letter) || letter == '_'))
                {
                    return false;
                }
            }
            return true;
        }

        static bool _is_upper_snake_case""",
    """                if (!(_is_lower(letter) || _is_upper(letter) || _is_digit(letter) || letter == '_'))
                {
                    return false;
                }
            }
            return true;
        }

        static bool _is_upper_snake_case""")
row("S7 E0213 not reported", D, "            diagnostics::report(checker->diagnostics, code_t::e0213, range);\n", "")
row("S8 a module-level declaration's names not declared", D,
    """                if (symbol._value != 0)
                {
                    _record_symbol(context, name_node, symbol);
                    _bind(checker, context, symbol);
                }""",
    """                if (symbol._value != 0)
                {
                    _record_symbol(context, name_node, symbol);
                }""")
row("S9 a name of a type not making an alias", D,
    """            if (row.flags & SYMBOL_TYPE)
            {
                return _definition_class_t::alias;
            }""", """            if (false)
            {
                return _definition_class_t::alias;
            }""")
row("S10 a name-only cycle decided by where the walk started", D,
    "                    const symbol_row_t &row = _row(checker, head);\n", "                    const symbol_row_t &row = _row(checker, first);\n")
row("S11 two parameters of one name accepted", D,
    "            if (earlier && earlier->function._value == function._value)\n", "            if (earlier && earlier->function._value == function._value && !_reversion)\n", flagged=True)
row("S12 a `&mutable` parameter's mode lost", D,
    "parameter_mode_t mode = (flags & syntax::NODE_MUTABLE) ? parameter_mode_t::mutable_reference : ((flags & syntax::NODE_REFERENCE) ? parameter_mode_t::reference : parameter_mode_t::value);",
    "parameter_mode_t mode = (flags & syntax::NODE_REFERENCE) ? parameter_mode_t::reference : parameter_mode_t::value;")
row("S13 a parameter shadowing a module name accepted", D,
    """            symbol_t visible = _lookup(checker, context, name);
            if (visible._value == 0)""", """            symbol_t visible = {0};
            if (visible._value == 0)""")
row("S14 a parameter's name not checked", D,
    "            _check_name(checker, context, name_node, false);\n            const _parameter_name_t *earlier", "            const _parameter_name_t *earlier")
row("S15 an annotation not ending unsupported", D,
    "                    _unsupported(checker, feature_t::annotations, context.file, _range(context, syntax::child(context.tree, node, index)));\n", "                    PYCO_SCRIPT_UNUSED(checker);\n")
row("S16 the status naming the last feature met", D,
    "            bool earlier = model->feature == feature_t::none || file < model->feature_file || (file == model->feature_file && range.start._value < model->feature_range.start._value);",
    "            bool earlier = true;")
row("S17 an undefined name reported at every use", D,
    """            if (core::find(&scope.undefined, name))
            {
                return;
            }""", """            if (false)
            {
                return;
            }""")
row("S18 an unused untyped float's default type taken in an unsupported compilation", D,
    "            if (model->feature == feature_t::none)\n            {\n                _finish_untyped_floats(&checker);",
    "            if (true)\n            {\n                _finish_untyped_floats(&checker);")
row("S19 E0213's fix keeping the lower-case name", D,
    "if (!core::append_byte(upper, _is_lower(letter) ? static_cast<char>(letter - 'a' + 'A') : letter))",
    "if (!core::append_byte(upper, letter))")
row("S20 a duplicate's label at the later file", D,
    "                diagnostics::label(checker->diagnostics, _range(_context(checker, other.file), other.name_node), core::text(\"declared here first\"));\n                return false;",
    "                diagnostics::label(checker->diagnostics, _range(context, other.name_node), core::text(\"declared here first\"));\n                return false;")
# ---- semantic: constants and cycles ----
row("S21 a self-reference not a cycle", C,
    "declared.self_dependent = declared.self_dependent || dependency._value == current._value;", "PYCO_SCRIPT_UNUSED(current);")
row("S22 a child's lowlink not passed to its parent", C,
    "parent.lowlink = lowlink < parent.lowlink ? lowlink : parent.lowlink;", "PYCO_SCRIPT_UNUSED(parent);")
row("S23 E0210 at the component's root, not its first member", C,
    "            if (members > 1 && !core::stable_sort(component, _earlier, nullptr, checker->allocator))",
    "            if (false && members > 1 && !core::stable_sort(component, _earlier, nullptr, checker->allocator))")
row("S24 a cycle's members not made erroneous", C,
    "                    member.flags |= SYMBOL_ERRONEOUS;\n                    member.type = TYPE_ERROR;", "                    PYCO_SCRIPT_UNUSED(member);")
row("S25 a constant's dependencies not gathered", C,
    "if (symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::constant && !core::push(&checker->dependencies, symbol))",
    "if (symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::none && !core::push(&checker->dependencies, symbol))")
row("S26 an unused untyped float not given its default type", C,
    "                PYCO_SCRIPT_UNUSED(_take_float(checker, row.value, TYPE_FLOAT32, _range(context, _value_node(context, row.node)), false, &bits)); // an error is reported where it stands",
    "                PYCO_SCRIPT_UNUSED(context);\n                PYCO_SCRIPT_UNUSED(bits);")
row("S27 E0211's fix machine where it is manual", C,
    "bool certain = is_scalar(type) && is_untyped(value.type);", "bool certain = true;")
row("S28 a typed definition's untyped value not converted", C,
    """                if (is_untyped(operand.type) && is_numeric(written))
                {
                    operand = _convert(""", """                if (false)
                {
                    operand = _convert(""")
# ---- semantic: expressions ----
row("S29 E9902 not reported", X,
    """                if (!kept)
                {
                    diagnostics::report(checker->diagnostics, code_t::e9902, range);""", """                if (!kept && false)
                {
                    diagnostics::report(checker->diagnostics, code_t::e9902, range);""")
row("S30 an untyped integer not held to its type's range", X,
    "bool fits = is_integer(target) ? core::fits(constant.integer, bit_width(target), is_signed(target), &bits) : _integer_as_float(constant.integer, same(target, TYPE_FLOAT32) ? 0 : 1, &bits);",
    "bool fits = true;\n                if (is_integer(target))\n                {\n                    bits = core::low_bits(constant.integer);\n                }\n                else\n                {\n                    PYCO_SCRIPT_UNUSED(_integer_as_float(constant.integer, same(target, TYPE_FLOAT32) ? 0 : 1, &bits));\n                }")
row("S31 a float constant taken by an integer type", X,
    """            else if (is_integer(target))
            {
                // A float constant is never an integer, even when it is whole (03).""", """            else if (false)
            {
                // A float constant is never an integer, even when it is whole (03).""")
row("S32 E0309 for an operation on an infinite operand", X,
    """            if (_is_finite(type, first) && _is_finite(type, second) && !_is_finite(type, bits))
            {
                diagnostics::report(checker->diagnostics, code_t::e0309, range);""", """            if (!_is_finite(type, bits))
            {
                diagnostics::report(checker->diagnostics, code_t::e0309, range);""")
row("S33 each float type's E0309 a computation of its own", X,
    "                    if (computation == 0)\n                    {\n                        computation = _computation(",
    "                    if (true)\n                    {\n                        computation = _computation(")
row("S34 E0306 not reported for an untyped divisor", X,
    """                if (division && core::is_zero(second.integer))
                {""", """                if (false)
                {""")
row("S35 two untyped integers compared in float", X,
    "                if (same(first_value.type, TYPE_UNTYPED_INTEGER) && same(second_value.type, TYPE_UNTYPED_INTEGER))\n                {\n                    int32_t order",
    "                if (false)\n                {\n                    int32_t order")
row("S36 two untyped floats compared in float64", X,
    "_adapt(checker, context, first, left.range, &left.operand, TYPE_FLOAT32) != _adapted_t::adapted ||\n                    _adapt(checker, context, second, right.range, &right.operand, TYPE_FLOAT32) != _adapted_t::adapted",
    "_adapt(checker, context, first, left.range, &left.operand, TYPE_FLOAT64) != _adapted_t::adapted ||\n                    _adapt(checker, context, second, right.range, &right.operand, TYPE_FLOAT64) != _adapted_t::adapted")
row("S37 a ternary's mismatched arm accepted", X,
    "                else if (adapted == _adapted_t::mismatch || !same(arm->type, type))", "                else if (adapted == _adapted_t::mismatch)")
row("S38 a constant ternary always choosing its else", X,
    """                    if (_constant(checker, core::at(parts, index).value).bits)
                    {""", """                    if (false)
                    {""")
row("S39 a negative constant shift count accepted", X,
    """                    if (by.negative)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0307, count.range);""", """                    if (false)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0307, count.range);""")
row("S40 a negation keeping a literal's sign for its exact value", X,
    "                detail.negated = !detail.negated;\n", "")
row("S41 E0315's other-language spellings without their fix", X,
    """                if (core::equal(written, core::text(SPELLINGS[index].written)))""", """                if (false)""")
# ---- semantic: calls ----
row("S42 a literal converted to an integer through float32 (C1)", K,
    """                if (detail.decimal)
                {
                    // A literal's exact value, truncated, with no float type in between (03, C1).""", """                if (false)
                {
                    // A literal's exact value, truncated, with no float type in between (03, C1).""")
row("S43 a float64 constant beyond float32 accepted (C2)", K,
    "            if (_is_finite(constant.type, constant.bits) && !_is_finite(target, bits))", "            if (false)")
row("S44 E0310's fix not written", K,
    """                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("compare with zero"));
                diagnostics::edit(checker->diagnostics, call, _joined(checker, _text(checker, argument), core::text(" != 0")));""", """                diagnostics::edit(checker->diagnostics, call, _joined(checker, _text(checker, argument), core::text("")));""")
row("S45 a signed type's smallest limit off by one", K,
    "*bits = maximum ? largest : ~largest; // the smallest is the largest's complement, sign-extended",
    "*bits = maximum ? largest : 0 - largest;")
row("S46 a one-type built-in's mismatched argument accepted", K,
    "if (one_type && (!is_numeric(written) || (!same(type, TYPE_NONE) && !same(type, written))))", "if (one_type && !is_numeric(written))")
row("S47 an untyped float in a built-in not making the default float", K,
    "type = any_float ? TYPE_FLOAT32 : TYPE_INT32;", "type = TYPE_INT32;")
row("S48 saturating_convert of an untyped integer clamped the wrong way", K,
    "_integer_limit(target, !constant.integer.negative, &bits);", "_integer_limit(target, constant.integer.negative, &bits);")
row("S49 bit_cast's untyped float taking int", K,
    "type_t default_type = same(operand.type, TYPE_UNTYPED_FLOAT) ? TYPE_FLOAT32 : TYPE_INT32;", "type_t default_type = TYPE_INT32;")
row("S50 a call of a value accepted", K,
    """                case syntax::node_kind_t::arguments:
                    diagnostics::report(checker->diagnostics, code_t::e0521, _through(context, node, index - 1));
                    return ERROR_OPERAND;""", """                case syntax::node_kind_t::arguments:
                    return ERROR_OPERAND;""")
row("S51 a call in a constant a function value", K,
    "feature_t feature = suffix_kind == syntax::node_kind_t::arguments ? feature_t::compile_time_calls :",
    "feature_t feature = suffix_kind == syntax::node_kind_t::arguments ? feature_t::function_values :")
# ---- semantic: types, folding, the dump ----
row("S52 a type interned again each time", T,
    """                if (equal)
                {
                    *type = {candidate};
                    return true;
                }""", """                if (false)
                {
                    *type = {candidate};
                    return true;
                }""")
row("S53 `%` folded as `/`", "pyco-script/src/core/evaluate.cpp",
    "                        trap = remainder(left, right, &value);", "                        trap = divide(left, right, &value);")
row("S54 the dump without resolutions", P,
    """            if (written && resolution != resolution_t::none)""", """            if (false)""")

# 003-04-1b: AI1 (an operand's E0304 at the operand, labelled at the use that gave the type), C1 for a ternary, AI2
# (a literal rounded once), and a keyword as an annotation's name (001/03 R3 as amended).
row("S55 an operand's E0304 left to the use (AI1)", X,
    "            if (error.code != code_t::none && error.computation == 0)\n            {\n                if (*record == 0)",
    "            if (false)\n            {\n                if (*record == 0)")
row("S56 the use that gave the type not labelled (AI1)", G,
    "            if (computation.code == diagnostics::code_t::e0304 && given)", "            if (computation.code == diagnostics::code_t::none && given)")
row("S57 a label for the default type, which no use gave (AI1)", C,
    "_value_node(context, row.node)), false, &bits));", "_value_node(context, row.node)), true, &bits));")
row("S58 an operand's E0304 a record per type (AI1)", X,
    "                if (*record == 0)\n                {\n                    *record = _computation(",
    "                if (true)\n                {\n                    *record = _computation(")
row("S59 a ternary arm's E0304 at the whole ternary (AI1)", X,
    ".range = _range(context, arm)}", ".range = _range(context, node)}")
row("S60 a constant ternary keeping its arm's exact decimal (C1)", X,
    "            _float_detail_t detail = {};\n            uint64_t bits[2] = {};\n            uint32_t record = 0;",
    "            _float_detail_t detail = same(_constant(checker, arm.operand.value).type, TYPE_UNTYPED_FLOAT) ? _float_detail(checker, arm.operand.value) : _float_detail_t{};\n            uint64_t bits[2] = {};\n            uint32_t record = 0;")
row("S61 a float literal rounded through float64 to float32 (AI2)", X,
    "                float32_t as_float32 = core::round_to_float32(*decimal);",
    "                float32_t as_float32 = static_cast<float32_t>(core::round_to_float64(*decimal));")
row("M1 a path both a file and a directory read as the file (E1703)", R,
    "            if (file.length && files.count)\n", "            if (false)\n")
row("M2 a path that names nothing reported as E1703", R,
    "                return _answer(resolver, dotted, {.kind = import_kind_t::none, .code = code_t::e1702});",
    "                return _answer(resolver, dotted, {.kind = import_kind_t::none, .code = code_t::e1703});")
row("M3 a directory module not taking a file a file module read (E1704)", R,
    "                core::at(&resolver->reads, *read).found = found;\n", "                PYCO_SCRIPT_UNUSED(found);\n")
row("M4 a file module of a file a directory module holds accepted (E1704)", R,
    "                if (read && core::at(&resolver->found, core::at(&resolver->reads, *read).found).directory)",
    "                if (read && false)")
row("M5 a script module of a reserved path accepted (E1712)", R,
    "                if (file.length || files.count || (reserved && host))\n", "                if (reserved && host)\n")
row("M6 the host's modules not asked about", R,
    "            bool host = resolver->source->is_host_module(resolver->source->user_data, dotted);",
    "            bool host = false;")
row("M7 a directory's files read in the source's order", R,
    "            PYCO_SCRIPT_UNUSED(user_data); // paths alone order paths\n            return core::compare(first, second) < 0;",
    "            PYCO_SCRIPT_UNUSED(user_data); // paths alone order paths\n            return false && core::compare(first, second) < 0;")
row("M8 the modules out of path order", R,
    "            return core::compare(core::at(&resolver->found, first).path, core::at(&resolver->found, second).path) < 0;",
    "            return core::compare(core::at(&resolver->found, first).path, core::at(&resolver->found, second).path) > 0;")
row("M9 E1711 at the walk's first module, not the first in path order", R,
    "                if (first == UINT32_MAX || core::compare(core::at(&program->modules, module).path, core::at(&program->modules, first).path) < 0)",
    "                if (first == UINT32_MAX)")
row("M10 a module that imports itself not a cycle", R,
    "                        for (uint32_t index = core::at(&graph.first_import, current); index < end && !cycle; index++)",
    "                        for (uint32_t index = core::at(&graph.first_import, current); index < end && false; index++)")
row("M11 E1711's labels not written", R,
    "core::at(&graph->member, import.module) && index != closing)", "core::at(&graph->member, import.module) && false)")
row("M12 a module's lowlink not passed to the importing module", R,
    "                        uint32_t &parent = core::at(&graph.lowlink, core::at(&graph.frames, graph.frames.count - 1).module);\n                        parent = lowlink < parent ? lowlink : parent;",
    "                        PYCO_SCRIPT_UNUSED(lowlink);")
row("M13 a covered file module's imports reported with the answer's code (E1704)", R,
    "                code_t code = answer.kind == import_kind_t::module ? code_t::e1704 : answer.code;",
    "                code_t code = answer.kind == import_kind_t::module ? code_t::e1703 : answer.code;")
row("M14 a file's imports not looked in", D,
    """            found = core::find(&core::at(&checker->file_scopes, context.file).names, name);
            if (found)
            {
                return *found;
            }
            found = core::find(&core::at(&checker->scopes, context.module).names, name);""",
    """            found = core::find(&core::at(&checker->scopes, context.module).names, name);""")
row("M15 an imported name meaning itself, not its definition", D,
    "            return row.kind == symbol_kind_t::imported_name && row.target._value != 0 ? row.target : symbol;",
    "            return row.kind == symbol_kind_t::none ? row.target : symbol;")
row("M16 a private name imported selectively (E1705)", D,
    "                        if (found && ((_row(checker, *found).flags & SYMBOL_EXPORTED) || (_row(checker, *found).flags & SYMBOL_ERRONEOUS)))",
    "                        if (found)")
row("M44 a selective import of a definition in error reported (E1705)", D,
    "                        if (found && ((_row(checker, *found).flags & SYMBOL_EXPORTED) || (_row(checker, *found).flags & SYMBOL_ERRONEOUS)))",
    "                        if (found && (_row(checker, *found).flags & SYMBOL_EXPORTED))")
row("M17 E1705's note left out", D,
    """                            diagnostics::report(checker->diagnostics, code_t::e1705, range, _text(checker, range));
                            if (found)""", """                            diagnostics::report(checker->diagnostics, code_t::e1705, range, _text(checker, range));
                            if (false)""")
row("M18 a private name reached through its module (E1713)", D,
    "            if (found && (_row(checker, *found).flags & SYMBOL_EXPORTED))", "            if (found)")
row("M19 E1713 at the selector alone", D,
    "                source::range_t range = _span(_range(context, syntax::child(context.tree, postfix, 0)), _range(context, selector));",
    "                source::range_t range = _range(context, selector);")
row("M20 a module's name as a value accepted (E1715)", X,
    """            case symbol_kind_t::module_name:
                if (!(row.flags & SYMBOL_ERRONEOUS))
                {
                    _module_used(checker, context, node);
                }""", """            case symbol_kind_t::module_name:
                if (false)
                {
                    _module_used(checker, context, node);
                }""")
row("M21 a module's name as a type accepted (E1715)", X,
    """                if (row.kind == symbol_kind_t::module_name)
                {
                    _module_used(checker, context, node);
                }
                else if (row.kind == symbol_kind_t::built_in_type)""", """                if (row.kind == symbol_kind_t::module_name)
                {
                }
                else if (row.kind == symbol_kind_t::built_in_type)""")
row("M22 a module called accepted (E1715)", K,
    """            if (!(_row(checker, symbol).flags & SYMBOL_ERRONEOUS))
            {
                _module_used(checker, context, operand_node);
            }""", """            if (false)
            {
                _module_used(checker, context, operand_node);
            }""")
row("M23 a second import of one form accepted (E1706)", D,
    "            if ((alias != 0 && names != 0) || earlier == 0)\n", "            if ((alias != 0 && names != 0) || earlier == 0 || _reversion)\n", flagged=True)
row("M24 an aliased import read as another form", D,
    "                if (alias != 0 || names == 0)\n                {\n                    uint32_t name_node = _bound_name(",
    "                if (alias == 0 && names == 0)\n                {\n                    uint32_t name_node = _bound_name(")
row("M25 E1706's fix leaving the import's line", D,
    "            if (!starts_line || !ends_line)\n", "            if (!starts_line || !ends_line || true)\n")
row("M26 an import and a definition's E0201 at the earlier", D,
    "                if (_declared_before(checker, other, row))", "                if (!_declared_before(checker, other, row))")
row("M27 two imports of one name accepted", D,
    "            if (earlier)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));\n                diagnostics::label(checker->diagnostics, _range(context, _row(checker, *earlier).name_node), core::text(\"declared here first\"));",
    "            if (earlier && false)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));\n                diagnostics::label(checker->diagnostics, _range(context, _row(checker, *earlier).name_node), core::text(\"declared here first\"));")
row("M28 a missing entry point unreported (E2006)", D,
    "                diagnostics::report(checker->diagnostics, code_t::e2006, {.start = end, .end = end}, required);",
    "                PYCO_SCRIPT_UNUSED(end);")
row("M29 an entry point's parameters accepted (E2007)", D,
    "                entry = !generic && (same(row.type, TYPE_ERROR) || parameter_count(&checker->model->types, row.type) == 0);",
    "                entry = !generic;")
row("M30 a generic entry point accepted (E2007)", D,
    "                bool generic = _kind(context, part) == syntax::node_kind_t::type_parameters;",
    "                bool generic = _kind(context, part) == syntax::node_kind_t::error;")
row("M31 E2007's note not the registration", D,
    "core::text(\" :: function()`, with any results, async or not\")", "core::text(\" :: function()`\")")
row("M32 an unreadable definition declaring nothing", D,
    "            if (first + 1 > node.last_token || syntax::kind(core::at(&tokens, first)) != syntax::token_kind_t::identifier",
    "            if (true || syntax::kind(core::at(&tokens, first)) != syntax::token_kind_t::identifier")
row("M33 an import of a host's module not ending the compilation", D,
    """            feature_t feature = _import_feature(import.kind);
            if (feature != feature_t::none)
            {
                _unsupported(checker, feature, context.file, _range(context, syntax::child(context.tree, item, 0)));""",
    """            feature_t feature = _import_feature(import.kind);
            if (false)
            {
                _unsupported(checker, feature, context.file, _range(context, syntax::child(context.tree, item, 0)));""")
row("M34 a qualified constant not a dependency", C,
    "                _depend(checker, _export(checker, context, node, module, false));", "                PYCO_SCRIPT_UNUSED(module);")
row("M35 a qualified name's resolution not recorded", K,
    "                _record_resolution(context, callee_node, resolution_t::export_name);\n", "")
row("M36 a module path's case unchecked (E0207)", D,
    "                    _check_spelling(checker, _range(context, syntax::child(context.tree, path, name)), false); // E0207's module paths",
    "                    PYCO_SCRIPT_UNUSED(name); // E0207's module paths")
row("M37 a diagnostic beyond the reach not held to a tag", SE,
    "                if (!found)\n                {\n                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = reached(diagnostic.code)",
    "                if (!found && reached(diagnostic.code))\n                {\n                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = reached(diagnostic.code)", suite_name="spec")
row("M38 a met tag beyond the reach counted as exact", SE,
    "                else if (!reached(expected.code))\n", "                else if (!reached(expected.code) && !matched.data[tag])\n", suite_name="spec")
row("M39 an unsupported compilation's unmet checker tag failing", SE,
    "                else if (unsupported && phase_of(expected.code) == phase_t::checker)", "                else if (unsupported && false)", suite_name="spec")
row("M40 an unsupported compilation's unmet syntax tag waiting", SE,
    "                else if (unsupported && phase_of(expected.code) == phase_t::checker)", "                else if (unsupported)", suite_name="spec")
row("M41 E2006 left out of the checker's table", SE,
    "            case code_t::e2006:\n", "", suite_name="spec")
row("M42 a manifest entry's text the file's, freed with it", SM,
    "                kept = kept && keep(&manifest->_text, entry.file, &entry.file) && keep(&manifest->_text, entry.anchor, &entry.anchor) && keep(&manifest->_text, entry.feature, &entry.feature);\n",
    "", suite_name="spec")
row("M43 a diagnostic's file the registry's place, not the example's", SE,
    "                    .file = core::at(&compiled->example_files, start.file),", "                    .file = specification->examples.data[example].first_file + start.file,", suite_name="spec")

# ---- 003-04-2b: AJ1-AJ5 and an import's empty list ----
row("M45 a host's module of a reserved path accepted (E1712, AJ5)", R,
    "                if (file.length || files.count || (reserved && host))\n", "                if (file.length || files.count)\n")
row("M46 a file's registry module left the walk's (AJ1)", R,
    "                source::set_module(resolver->registry, placed.registered, core::at(&module_of, placed.found));\n", "")
row("M48 E1706's paths compared on their first name alone (AJ4)", D,
    "            for (uint32_t index = 0; index < count && kept; index++)\n            {\n                kept = (index == 0 || core::append_byte(&seen->dotted, '.'))",
    "            for (uint32_t index = 0; index < count && index < 1 && kept; index++)\n            {\n                kept = (index == 0 || core::append_byte(&seen->dotted, '.'))")
row("M49 a repeated list's new names left unbound (AJ2)", D,
    "                    if (_kind(context, name_node) != syntax::node_kind_t::name || _bound_once(&seen, slot, context, true, name_node))",
    "                    if (_kind(context, name_node) != syntax::node_kind_t::name || _bound_once(&seen, slot, context, true, name_node) || (_reversion && core::at(&seen.first_selective, slot) != 0))", flagged=True)
row("M50 a repeated qualified import's own name left unbound (AJ2)", D,
    "                    if (!_bound_once(&seen, slot, context, false, name_node))",
    "                    if (!_bound_once(&seen, slot, context, false, name_node) && !(_reversion && core::at(&seen.first_qualified, slot) != 0))", flagged=True)
row("M51 a name two imports bind bound twice (AJ2)", D,
    "            return earlier != 0;\n", "            return false;\n")
row("M52 an E1714 import compared with an earlier one (AJ2)", D,
    "            if ((alias != 0 && names != 0) || earlier == 0)\n", "            if (earlier == 0)\n")
row("M53 a later import compared with an E1714 one (AJ2)", D,
    "            if (alias == 0 || names == 0)\n            {\n                // E1714's", "            if (true)\n            {\n                // E1714's")
row("M54 a second list's new names not given to the first (AJ3)", D,
    "            if (added->bytes.count == 0)\n", "            if (true)\n")
row("M55 names an earlier list has given to the first again (AJ3)", D,
    "                if (again || _bound_before(seen, slot, true, _name(context, name_node)) != 0)", "                if (again || (_bound_before(seen, slot, true, _name(context, name_node)) != 0 && false))")
row("M56 a name listed twice given to the first twice (AJ3)", D,
    "                bool again = core::find(&seen->listed, key) != nullptr;", "                bool again = false && core::find(&seen->listed, key) != nullptr;")
row("M57 a second qualified import under its own name fixed by hand (AJ3, machine since 05-2)", UZ,
    "            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::view(message));\n            diagnostics::edit(checker->diagnostics, removed, {});\n            // The second's name",
    "            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::view(message));\n            diagnostics::edit(checker->diagnostics, removed, {});\n            // The second's name")
row("M58 a second qualified import of the same name fixed by hand (AJ3)", D,
    "            if (_bound_before(seen, slot, false, _name(context, bound)) != 0)\n", "            if (_bound_before(seen, slot, false, _name(context, bound)) != 0 && false)\n")
BD = "pyco-script/src/semantic/bodies.cpp"
row("B1 a block's names visible after it", BD,
    "                core::remove(&body->names, _row(checker, core::at(&body->declared, index)).name);\n",
    "                if (!_reversion)\n                {\n                    core::remove(&body->names, _row(checker, core::at(&body->declared, index)).name);\n                }\n", flagged=True)
row("B2 the ban unchecked in a body", BD,
    "            symbol_t visible = _lookup(checker, context, _name(context, name_node));\n            if (visible._value == 0)\n",
    "            symbol_t visible = _lookup(checker, context, _name(context, name_node));\n            if (visible._value == 0 || _reversion)\n", flagged=True)
row("B3 a refused local unbound against a name outside the body", BD,
    "            if ((free || !core::find(&context.body->names, row.name)) && (", "            if ((free) && (", suite_name="spec")
row("B4 E0201's `=` fix for a local missing", BD,
    "            if (define != 0 && other.kind == symbol_kind_t::local)", "            if (define != 0 && other.kind == symbol_kind_t::none)")
row("B5 E0203's search skipped", BD,
    "            uint32_t later = _declared_further_down(checker, context, name);", "            uint32_t later = _reversion ? 0 : _declared_further_down(checker, context, name);", flagged=True)
row("B6 E0203's search past the statement being checked", BD,
    "                if (found && found->statement >= block.statement)", "                if (found && found->statement > block.statement)")
row("B7 E0202 at every use in a body", BD,
    "            if (core::find(&body->undefined, name))\n", "            if (core::find(&body->undefined, name) && !_reversion)\n", flagged=True)
row("B8 E0202's note on a read", BD,
    "            if (assignment != 0)\n            {\n                // `=` where `:=` was meant", "            if (assignment == 0)\n            {\n                // `=` where `:=` was meant")
row("B9 an untyped local left untyped", BD,
    "            if (!is_untyped(operand.type))\n            {\n                return operand;\n            }\n            type_t type = same(operand.type, TYPE_UNTYPED_FLOAT)",
    "            if (!is_untyped(operand.type) || _reversion)\n            {\n                return operand;\n            }\n            type_t type = same(operand.type, TYPE_UNTYPED_FLOAT)", flagged=True)
row("B10 E0316 unreported", BD,
    "                diagnostics::report(checker->diagnostics, code_t::e0316, _range(context, node));\n            }\n        }", "            }\n        }")
row("B11 E0515 at the value", BD,
    "                diagnostics::report(checker->diagnostics, code_t::e0515, _range(context, names));", "                diagnostics::report(checker->diagnostics, code_t::e0515, _range(context, _reversion ? value : names));", flagged=True)
row("B14 `_ := value` accepted (E0404)", BD,
    "            if (blanks)\n", "            if (blanks && !_reversion)\n", flagged=True)
row("B15 E0205's manual fix by machine", BD,
    "            bool certain = !valued || already || (is_scalar(type) && untyped);", "            bool certain = true;")
row("B16 E0205's untyped value not converted", BD,
    "                if (untyped && is_scalar(type))\n", "                if (untyped && is_scalar(type) && !_reversion)\n", flagged=True)
row("B17 a misplaced function's body left unchecked", BD,
    "                if (!core::push(&checker->misplaced, function))", "                if (!_reversion && !core::push(&checker->misplaced, function))", flagged=True)
row("B18 a misplaced type not ending `unsupported`", BD,
    "            _unsupported(checker, feature, context.file, _range(context, node));\n            symbol_row_t row = _local_row(",
    "            if (!_reversion)\n            {\n                _unsupported(checker, feature, context.file, _range(context, node));\n            }\n            symbol_row_t row = _local_row(", flagged=True)
row("B19 a local constant not a constant expression", BD,
    "            constant.requires_constant = true;\n", "            constant.requires_constant = false;\n")
row("B20 E0507's fix missing", BD,
    "                _make_mutable(checker, row);\n                return TYPE_ERROR;", "                if (!_reversion)\n                {\n                    _make_mutable(checker, row);\n                }\n                return TYPE_ERROR;", flagged=True)
row("B21 a loop variable assigned as E0413", BD,
    "                diagnostics::report(checker->diagnostics, code_t::e0408, range);", "                diagnostics::report(checker->diagnostics, code_t::e0413, range);")
row("B22 a local constant assigned as E0413", BD,
    "            case symbol_kind_t::constant:\n            case symbol_kind_t::local_constant:\n                diagnostics::report(checker->diagnostics, code_t::e0204",
    "            case symbol_kind_t::constant:\n                diagnostics::report(checker->diagnostics, code_t::e0204")
row("B23 a qualified constant assigned as E0413", BD,
    "                if (row.kind == symbol_kind_t::constant)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0204, range, _text(checker, range));\n                }\n                else if",
    "                if (row.kind == symbol_kind_t::constant && !_reversion)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0204, range, _text(checker, range));\n                }\n                else if", flagged=True)
row("B24 none discarded (E0514)", BD,
    "                if (_is_results(checker, operand.type) && result_count(&checker->model->types, operand.type) == 0)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0514, _range(context, value));\n                }\n            }\n            else if (count == 1 && target_count > 1)",
    "                PYCO_SCRIPT_UNUSED(operand);\n            }\n            else if (count == 1 && target_count > 1)")
row("B26 a compound assignment's operator unchecked", BD,
    "            _operand_t result = _binary(checker, context, operation, left, right, _range(context, node));", "            _operand_t result = _reversion ? operand : _binary(checker, context, operation, left, right, _range(context, node));", flagged=True)
row("B27 a bool incremented", BD,
    "            if (!is_numeric(type))\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0302, _range(context, node));",
    "            if (!is_numeric(type) && !_reversion)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0302, _range(context, node));", flagged=True)
row("B28 a value dropped as E0402", BD,
    "                    diagnostics::report(checker->diagnostics, code_t::e0403, range);", "                    diagnostics::report(checker->diagnostics, code_t::e0402, range);")
row("B29 a call returning nothing dropping a value", BD,
    "                    if (_is_results(checker, operand.type) && result_count(&checker->model->types, operand.type) == 0)\n                    {\n                        return;\n                    }\n                    diagnostics::report(checker->diagnostics, code_t::e0403",
    "                    if (_is_results(checker, operand.type) && result_count(&checker->model->types, operand.type) == 7)\n                    {\n                        return;\n                    }\n                    diagnostics::report(checker->diagnostics, code_t::e0403")
row("B30 a conversion as a call (R2)", BD,
    "(resolution == resolution_t::call || resolution == resolution_t::built_in_call)", "(resolution == resolution_t::call || resolution == resolution_t::built_in_call || resolution == resolution_t::conversion)")
row("B31 E0402's note for `!=`", BD,
    "== syntax::token_kind_t::equal_equal)\n                {\n                    diagnostics::note(", "== syntax::token_kind_t::bang_equal)\n                {\n                    diagnostics::note(")
row("B32 a condition unchecked (E0401)", BD,
    "            if (!same(operand.type, TYPE_ERROR) && !same(operand.type, TYPE_BOOL))\n            {\n                _not_a_condition(checker, context, node, operand);",
    "            if (!same(operand.type, TYPE_ERROR) && !same(operand.type, TYPE_BOOL) && !_reversion)\n            {\n                _not_a_condition(checker, context, node, operand);", flagged=True)
row("B33 a binding condition's name undeclared", BD,
    ".node = condition, .name_node = binding, .type = TYPE_ERROR, .flags = SYMBOL_ERRONEOUS});\n                if (symbol._value != 0 && !core::find(&context.body->names, name) && (",
    ".node = condition, .name_node = binding, .type = TYPE_ERROR, .flags = SYMBOL_ERRONEOUS});\n                if (symbol._value != 0 && !_reversion && !core::find(&context.body->names, name) && (", flagged=True)
row("B34 a label an enclosing loop has accepted (E0407)", BD,
    "                    diagnostics::report(checker->diagnostics, code_t::e0407, range, _text(checker, range));\n                    break;", "                    if (!_reversion)\n                    {\n                        diagnostics::report(checker->diagnostics, code_t::e0407, range, _text(checker, range));\n                    }\n                    break;", flagged=True)
row("B36 range bounds not integers accepted (E0409)", BD,
    "            if (!integers)\n", "            if (!integers && !_reversion)\n", flagged=True)
row("B37 two untyped bounds `int64`", BD,
    "(right_untyped ? TYPE_INT32 : right.operand.type)", "(right_untyped ? TYPE_INT64 : right.operand.type)")
row("B38 a `by` step supported", BD,
    "                _unsupported(checker, feature_t::range_steps, context.file, _range(context, step));\n", "")
row("B39 a `for` over a value supported", BD,
    "                if (!same(operand.type, TYPE_ERROR))\n                {\n                    _unsupported(checker, feature_t::arrays, context.file, _range(context, iterable));",
    "                if (!same(operand.type, TYPE_ERROR) && !_reversion)\n                {\n                    _unsupported(checker, feature_t::arrays, context.file, _range(context, iterable));", flagged=True, suite_name="spec")
row("B42 a jump outside a loop as E0406", BD,
    "                diagnostics::report(checker->diagnostics, code_t::e0405, keyword, _text(checker, keyword));", "                diagnostics::report(checker->diagnostics, code_t::e0406, keyword, _text(checker, keyword));")
row("B43 a jump out of a deferred block allowed (E0416)", BD,
    "            if (body->defers > target->defers)", "            if (body->defers > target->defers + 1)")
row("B44 a return in a deferred block allowed (E0416)", BD,
    "            if (context.body->defers > 0)\n", "            if (context.body->defers > 1)\n")
row("B46 a loop's deferred blocks not recorded", BD,
    "{.node = node, .label = label, .defers = context.body->defers, .left = false}", "{.node = node, .label = label, .defers = 0, .left = false}")
row("B47 a `return` without a value accepted (E0502)", BD,
    "                if (wanted > 0)\n", "                if (wanted > 1)\n")
row("B48 a value for none as E0504", BD,
    "                diagnostics::report(checker->diagnostics, code_t::e0503,", "                diagnostics::report(checker->diagnostics, code_t::e0504,")
row("B49 a forwarded result list refused", BD,
    "                if (same(operand.type, TYPE_ERROR) || same(operand.type, result))", "                if (same(operand.type, TYPE_ERROR))")
row("B50 a returned value's type unchecked", BD,
    "                _given(checker, context, value, _expression(checker, context, value, type), type);", "                _expression(checker, context, value, type);")
row("B52 a body's parameters out of scope", BD,
    "                if (parameter._value != 0 && !core::find(&body->names, _row(checker, parameter).name) && !core::insert(&body->names, _row(checker, parameter).name, parameter))",
    "                if (parameter._value != 0 && !_reversion && !core::find(&body->names, _row(checker, parameter).name) && !core::insert(&body->names, _row(checker, parameter).name, parameter))", flagged=True)
row("B53 the bodies of the root module alone", BD,
    "            for (uint32_t file = 0; file < program->files.count && !checker->refused; file++)", "            for (uint32_t file = 0; file < (_reversion ? 1 : program->files.count) && !checker->refused; file++)", flagged=True, suite_name="spec")
# calls.cpp
row("B54 E0505's label missing", K,
    "                    diagnostics::label(checker->diagnostics, _range(_context(checker, row.file), row.name_node), core::text(\"defined here\"));\n", "")
row("B55 E0506's label missing", K,
    "            diagnostics::label(checker->diagnostics, _range(defined, syntax::child(defined.tree, parameter, _past_annotations(checker, defined, parameter))), core::view(label));\n", "            PYCO_SCRIPT_UNUSED(parameter);\n")
row("B56 an untyped argument not taking its parameter's type", K,
    "            _adapted_t adapted = _adapt(checker, context, inner, _range(context, inner), &operand, type);\n            if (adapted == _adapted_t::failed)\n            {\n                return false;\n            }\n            if (adapted == _adapted_t::mismatch || !same(operand.type, type))",
    "            _adapted_t adapted = _adapted_t::adapted;\n            if (adapted == _adapted_t::failed)\n            {\n                return false;\n            }\n            if (adapted == _adapted_t::mismatch || !same(operand.type, type))")
row("B57 a marker on a value's argument accepted (E0509)", K,
    "                inner = syntax::child(context.tree, argument, 0);\n                _marked_argument(checker, context, argument, kind, inner);\n            }\n            _operand_t operand = _expression(checker, context, inner, type);",
    "                inner = syntax::child(context.tree, argument, 0);\n            }\n            _operand_t operand = _expression(checker, context, inner, type);")
row("B58 a missing marker as E0510", K,
    "                diagnostics::report(checker->diagnostics, code_t::e0508, written);", "                diagnostics::report(checker->diagnostics, code_t::e0510, written);")
row("B59 E0522's fix replacing the `&`", K,
    "                diagnostics::edit(checker->diagnostics, {.start = marker.end, .end = marker.end}, core::text(\"mutable \"));", "                diagnostics::edit(checker->diagnostics, marker, core::text(\"mutable \"));")
row("B60 a constant writable", K,
    "            bool writable = row.kind == symbol_kind_t::local || (row.kind == symbol_kind_t::parameter && row.mode == parameter_mode_t::mutable_reference);",
    "            bool writable = row.kind != symbol_kind_t::none;")
row("B61 a `&mutable` parameter not writable", K,
    "            bool writable = row.kind == symbol_kind_t::local || (row.kind == symbol_kind_t::parameter && row.mode == parameter_mode_t::mutable_reference);",
    "            bool writable = row.kind == symbol_kind_t::local;")
row("B62 one variable twice accepted (E0511)", K,
    "            if (other != 0)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0511", "            if (other != 0 && !_reversion)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0511", flagged=True)
row("B63 two `&` arguments overlapping", K,
    "            uint32_t other = earlier ? (mutable_reference ? earlier->first : earlier->first_mutable) : 0;", "            uint32_t other = earlier ? earlier->first : 0;")
row("B64 a by-value argument recorded for E0511", K,
    "symbol_t variable = mode == parameter_mode_t::reference && passed ? _writable(checker, context, argument) : symbol_t{0};",
    "symbol_t variable = passed && mode != parameter_mode_t::mutable_reference ? _writable(checker, context, argument) : symbol_t{0};")
row("B65 an enclosing call's references seen by the call in its argument", K,
    "            uint32_t serial = ++checker->calls;", "            uint32_t serial = _reversion ? 1 : ++checker->calls;", flagged=True)
row("B66 a call's result the error type", K,
    "            return {.type = result_type(types, row.type), .value = {0}};", "            return {.type = TYPE_ERROR, .value = {0}};")
row("B68 an assertion's condition unchecked", K,
    "            if (!same(operand.type, TYPE_ERROR) && !same(operand.type, TYPE_BOOL))\n            {\n                _not_a_condition(checker, context, written, operand);",
    "            if (!same(operand.type, TYPE_ERROR) && !same(operand.type, TYPE_BOOL) && !_reversion)\n            {\n                _not_a_condition(checker, context, written, operand);", flagged=True)
row("B71 an assertion a value", K,
    "            return {.type = _no_results(checker), .value = {0}};", "            return {.type = TYPE_BOOL, .value = {0}};")
row("B72 a method's arguments unchecked", K,
    "                    _suffix_parts(checker, context, node, index + 1);\n", "")
row("B73 a method a field", K,
    "(called ? feature_t::methods : feature_t::structs)", "(called && !_reversion ? feature_t::methods : feature_t::structs)", flagged=True)
row("B74 a function's type arguments a function value", K,
    "(suffix_kind == syntax::node_kind_t::bracket ? feature_t::generics : feature_t::function_values)", "feature_t::function_values")
# expressions.cpp
row("B75 a local in a constant accepted (E0209)", X,
    "                if (context.requires_constant)\n                {\n                    // A variable is no constant (02)", "                if (context.requires_constant && !_reversion)\n                {\n                    // A variable is no constant (02)", flagged=True)
row("B77 a local constant without its value", X,
    "                return (row.flags & SYMBOL_ERRONEOUS) ? ERROR_OPERAND : _operand_t{.type = row.type, .value = row.value};", "                return (row.flags & SYMBOL_ERRONEOUS) ? ERROR_OPERAND : _operand_t{.type = row.type, .value = {0}};")
row("B78 several results as one value (E0514)", X,
    "            if (!_is_results(checker, operand.type))\n            {\n                return operand;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e0514, _range(context, node));",
    "            if (!_is_results(checker, operand.type) || _reversion)\n            {\n                return operand;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e0514, _range(context, node));", flagged=True)
row("B79 an arm returning nothing as E0514", X,
    "none ? code_t::e0419 : code_t::e0514", "none && !_reversion ? code_t::e0419 : code_t::e0514", flagged=True)
row("B80 untyped arms deaf to their place's type", X,
    "                type = is_numeric(expected) ? expected : (any_float ? TYPE_FLOAT32 : TYPE_INT32);", "                type = is_numeric(expected) && !_reversion ? expected : (any_float ? TYPE_FLOAT32 : TYPE_INT32);", flagged=True)
row("B81 every composite literal a struct's", X,
    "                feature_t feature = array ? feature_t::arrays : (type == syntax::node_kind_t::map_type ? feature_t::maps : (type == syntax::node_kind_t::optional_type ? feature_t::optionals : feature_t::structs));",
    "                feature_t feature = array && _reversion ? feature_t::structs : feature_t::structs;", flagged=True)
row("B82 an unsupported construct's parts unchecked", X,
    "            _unsupported_parts(checker, context, node);\n            return ERROR_OPERAND;", "            if (!_reversion)\n            {\n                _unsupported_parts(checker, context, node);\n            }\n            return ERROR_OPERAND;", flagged=True)
row("B84 `not` read as `-`", X,
    "            written = written == syntax::token_kind_t::keyword_not ? syntax::token_kind_t::bang : written; // E0313's, read as `!`\n", "", suite_name="spec")
row("B86 a body's names unseen", D,
    "            const symbol_t *found = context.body ? core::find(&context.body->names, name) : nullptr;", "            const symbol_t *found = nullptr;")
row("B87 the status naming the first construct met", D,
    "            bool earlier = model->feature == feature_t::none || file < model->feature_file || (file == model->feature_file && range.start._value < model->feature_range.start._value);",
    "            bool earlier = model->feature == feature_t::none || (_reversion && file == 0 && range.start._value == 0);", flagged=True)
row("B85 a name with E0104's character its case's error too", D,
    "                if (static_cast<unsigned char>(name.data[at]) >= 0x80)\n                {\n                    return code_t::none;", "                if (static_cast<unsigned char>(name.data[at]) >= 0x80 && !_reversion)\n                {\n                    return code_t::none;", flagged=True, suite_name="spec")
row("B88 an import a later definition clashes with still reached", D,
    "                bound.flags |= SYMBOL_ERRONEOUS;\n                bound.target = {0};\n", "                PYCO_SCRIPT_UNUSED(bound);\n", suite_name="spec")
row("B90 C4's end pass skipped for programs with functions", D,
    "            if (model->feature == feature_t::none)\n            {\n                _finish_untyped_floats(&checker);", "            if (model->feature == feature_t::none && !_reversion)\n            {\n                _finish_untyped_floats(&checker);", flagged=True)
row("B89 C4's end pass skipping local constants", C,
    "                bool constant = row.kind == symbol_kind_t::constant || row.kind == symbol_kind_t::local_constant;", "                bool constant = row.kind == symbol_kind_t::constant;")
row("B83 `and` read as no operator", G,
    "            case syntax::token_kind_t::keyword_and: // E0313's, which the parser reads as `&&`\n", "", suite_name="spec")
row("B91 05-1's table without E0416", SE,
    "            case code_t::e0416:\n", "", suite_name="spec")

# New reversion rows for 003-05-1b, from the audit's findings AK1 and AK2.
row("B92 a return out of a deferred block held to its results (AK1)", BD,
    "                diagnostics::report(checker->diagnostics, code_t::e0416, keyword, _text(checker, keyword));\n                _unwanted(checker, context, node);\n                return;\n",
    "                diagnostics::report(checker->diagnostics, code_t::e0416, keyword, _text(checker, keyword));\n")
row("B93 a type's form where a value goes left silent (AK2)", X,
    "                _resolve_type(checker, context, node);\n                return ERROR_OPERAND;\n            default:\n",
    "                return ERROR_OPERAND;\n            default:\n")
row("B93s a type's form where a value goes left silent (AK2), on the spec suite", X,
    "                _resolve_type(checker, context, node);\n                return ERROR_OPERAND;\n            default:\n",
    "                return ERROR_OPERAND;\n            default:\n", suite_name="spec")
row("B94 an unaccounted model judged by its comparison", SE,
    "            if (!accounted)\n", "            if (!accounted && !_reversion)\n", flagged=True, suite_name="spec")
row("SA1 a failed compilation's errors held unaccounted", SE,
    "            if (model->status != semantic::status_t::compiled)\n", "            if (model->status == semantic::status_t::unsupported)\n", suite_name="spec")
row("SA2 nodes' types not looked at", SE,
    "                    clean = !semantic::same(types.data[node], semantic::TYPE_ERROR);", "                    clean = _reversion || !semantic::same(types.data[node], semantic::TYPE_ERROR);", flagged=True, suite_name="spec")
row("SA3 an erroneous symbol's flag not looked at", SE,
    "                clean = !(row.flags & semantic::SYMBOL_ERRONEOUS) && !semantic::same(row.type, semantic::TYPE_ERROR);", "                clean = !semantic::same(row.type, semantic::TYPE_ERROR);", suite_name="spec")
row("SA4 a symbol's type not looked at", SE,
    "                clean = !(row.flags & semantic::SYMBOL_ERRONEOUS) && !semantic::same(row.type, semantic::TYPE_ERROR);", "                clean = !(row.flags & semantic::SYMBOL_ERRONEOUS);", suite_name="spec")
row("SA5 the universe's symbols judged as declared ones", SE,
    "            for (uint32_t symbol = model->first_declared; symbol < model->symbols.count && clean; symbol++)", "            for (uint32_t symbol = 1; symbol < model->symbols.count && clean; symbol++)", suite_name="spec")
row("SA6 a signature's result not looked at", SE,
    "                    clean = !semantic::same(semantic::result_type(table, type), semantic::TYPE_ERROR);", "                    clean = true;", suite_name="spec")
row("SA7 a signature's parameters not looked at", SE,
    "                        clean = !semantic::same(semantic::parameter_type(table, type, index), semantic::TYPE_ERROR);", "                        clean = _reversion || !semantic::same(semantic::parameter_type(table, type, index), semantic::TYPE_ERROR);", flagged=True, suite_name="spec")
row("SA8 a `results` type's types not looked at", SE,
    "                        clean = !semantic::same(semantic::result_at(table, type, index), semantic::TYPE_ERROR);", "                        clean = _reversion || !semantic::same(semantic::result_at(table, type, index), semantic::TYPE_ERROR);", flagged=True, suite_name="spec")

# 003-05-2's own rows: flow (F), warnings (W), renames and E1706's late fix (R), E0202's note (E), `T{}` (T), the
# bound-once record and the reach (K).
row("F1 E0501 never reported", BD,
    "            if (_block(checker, context, block) && !checker->refused)\n", "            if (_block(checker, context, block) && !checker->refused && !_reversion)\n", flagged=True)
row("F2 a statement that ends what follows ignored", BD,
    "                runs = _statement(checker, context, statement) && runs;", "                runs = (_statement(checker, context, statement) || _reversion) && runs;", flagged=True)
row("F3 W0401 again inside code that can't run", BD,
    "                if (!runs && !context.body->dead)\n", "                if (!runs)\n")
row("F4 a block's dead code left dead after it", BD,
    "            context.body->dead = dead;\n            return runs;", "            PYCO_SCRIPT_UNUSED(dead);\n            return runs;")
row("F5 an `if` without an `else` ending what follows", BD,
    "            return runs || !otherwise;", "            return runs || (!otherwise && _reversion && false);", flagged=True)
row("F6 an `if` ending when one branch ends", BD,
    "                    runs = _block(checker, context, part) || runs;", "                    runs = _block(checker, context, part) && runs;")
row("F7 every `while` endless", BD,
    "                endless = _is_true(context, condition);", "                endless = _is_true(context, condition) || _reversion;", flagged=True)
row("F8 `while { }` not endless", BD,
    "            bool endless = true;\n            uint32_t condition = index + 1 < count", "            bool endless = false;\n            uint32_t condition = index + 1 < count")
row("F9 parentheses hiding `true`", BD,
    "            while (_kind(context, node) == syntax::node_kind_t::parenthesized)", "            while (!_reversion && _kind(context, node) == syntax::node_kind_t::parenthesized)", flagged=True)
row("F10 a `break` leaving nothing", BD,
    "            target->left = target->left || _kind(context, node) == syntax::node_kind_t::break_statement;", "            target->left = target->left || (!_reversion && _kind(context, node) == syntax::node_kind_t::break_statement);", flagged=True)
row("F11 a `continue` leaving its loop", BD,
    "            target->left = target->left || _kind(context, node) == syntax::node_kind_t::break_statement;", "            target->left = target->left || _kind(context, node) != syntax::node_kind_t::none;")
row("F12 a `break` in error leaving its loop", BD,
    "                diagnostics::report(checker->diagnostics, code_t::e0416, keyword, _text(checker, keyword));\n                return;\n            }\n            target->left", "                diagnostics::report(checker->diagnostics, code_t::e0416, keyword, _text(checker, keyword));\n            }\n            target->left")
row("F13 a `for` ending what follows", BD,
    "            return true; // its range may be empty", "            return false; // its range may be empty")
row("F14 a `match` judged as running on", BD,
    "                return _kind(context, syntax::child(context.tree, node, 0)) != syntax::node_kind_t::match;", "                return true;")
row("F15 a statement the parser could not read judged as running on", BD,
    "                return false; // an error node, which the parser reported (K4)", "                return true; // an error node, which the parser reported (K4)")
row("F16 E0501 for a result in error", BD,
    "            bool quiet = same(result, TYPE_ERROR) || (several && result_count(types, result) == 0);", "            bool quiet = several && result_count(types, result) == 0;")
row("F17 E0501 for a function without results", BD,
    "            bool quiet = same(result, TYPE_ERROR) || (several && result_count(types, result) == 0);", "            bool quiet = same(result, TYPE_ERROR);")
row("F18 E0501 for one of several results in error", BD,
    "                quiet = same(result_at(types, result, index), TYPE_ERROR);", "                quiet = !_reversion && same(result_at(types, result, index), TYPE_ERROR);", flagged=True)
row("W1 writes counted as uses", BD,
    "            _row(checker, symbol).writes++; // a write alone, never a use (05 R5)", "            _use(checker, symbol);")
row("W2 writes not counted", BD,
    "            _row(checker, symbol).writes++; // a write alone, never a use (05 R5)", "            PYCO_SCRIPT_UNUSED(symbol);")
row("W3 W0202 as W0201", UZ,
    "row.writes == 0 ? code_t::w0201 : code_t::w0202", "code_t::w0201")
row("W4 `_` exempting nothing", UZ,
    "            return name.length > 0 && name.data[0] == '_';", "            return name.length > 0 && name.data[0] == '_' && _reversion && false;", flagged=True)
row("W5 warnings in an unsupported compilation", UZ,
    "            if (checker->model->feature == feature_t::none && !checker->refused)", "            if (!checker->refused)")
row("W6 a `&mutable` parameter only assigned as unused", UZ,
    "if (row.uses == 0 && !(row.mode == parameter_mode_t::mutable_reference && row.writes > 0) && !_exempt(checker, row))", "if (row.uses == 0 && !_exempt(checker, row))")
row("W7 W0402 at the whole label", UZ,
    "_warn(checker, code_t::w0402, row, _token_range(context, _node(context, row.name_node).first_token));", "_warn(checker, code_t::w0402, row, range);")
row("W8 exports not roots", UZ,
    "                if ((row.flags & SYMBOL_EXPORTED) || symbol == checker->entry._value)", "                if ((!_reversion && (row.flags & SYMBOL_EXPORTED)) || symbol == checker->entry._value)", flagged=True)
row("W9 the entry point not a root", UZ,
    "                if ((row.flags & SYMBOL_EXPORTED) || symbol == checker->entry._value)", "                if (row.flags & SYMBOL_EXPORTED)")
row("W10 W0203 by uses alone", UZ,
    "                    if (!core::at(&reached, symbol) && !(row.flags & SYMBOL_EXPORTED) && !_exempt(checker, row))", "                    if (row.uses == 0 && !(row.flags & SYMBOL_EXPORTED) && !_exempt(checker, row))")
row("W11 a body's uses no function's", BD,
    "            checker->owner = function;\n            if (_block", "            if (_block")
row("W12 a constant's uses not its own", C,
    "            checker->owner = constant;\n", "")
row("W13 W1701's fix leaving the import's line", UZ,
    "                        diagnostics::edit(checker->diagnostics, _removal(checker, context, row.node), {});\n                    }\n                    break;\n                case symbol_kind_t::imported_name:", "                        diagnostics::edit(checker->diagnostics, _range(context, row.node), {});\n                    }\n                    break;\n                case symbol_kind_t::imported_name:")
row("W14 W1702's fix one name though all are unused", UZ,
    "            if (all || at == count)", "            if (at == count)")
row("W15 W1702's fix of the last name leaving its comma", UZ,
    "{.start = _range(context, syntax::child(context.tree, names, at - 1)).end, .end = own.end}", "{.start = own.start, .end = own.end}")
row("W16 W1701 for a used import", UZ,
    "                case symbol_kind_t::module_name:\n                    if (row.uses == 0)", "                case symbol_kind_t::module_name:\n                    if (row.uses == 0 || _reversion)", flagged=True)
row("W17 W1702 for a used name", UZ,
    "                case symbol_kind_t::imported_name:\n                    if (row.uses == 0)", "                case symbol_kind_t::imported_name:\n                    if (row.uses == 0 || _reversion)", flagged=True)
row("R1 E0206 and E0207 reported at once, with no fix", D,
    "            if (code != code_t::none && !core::push(&checker->renames, {.code = code, .file = context.file, .node = node, .range = range}))\n            {\n                _refused(checker);\n            }",
    "            if (code != code_t::none)\n            {\n                diagnostics::report(checker->diagnostics, code, range, _text(checker, range));\n            }")
row("R2 a rename's uses in the first file alone", UZ,
    "                const _named_t &named = naming->named.data[index];\n                source::range_t range = {};",
    "                const _named_t &named = naming->named.data[index];\n                if (_reversion && named.file != 0)\n                {\n                    continue;\n                }\n                source::range_t range = {};", flagged=True)
row("R3 a selective import's entry not renamed", UZ,
    "            return row.kind == symbol_kind_t::imported_name ? row.target : symbol_t{0};", "            return row.kind == symbol_kind_t::imported_name && !_reversion ? row.target : symbol_t{0};", flagged=True)
row("R4 collisions ignored", UZ,
    " && !_collides(checker, taken, symbol, renamed, text);", " && (_reversion || !_collides(checker, taken, symbol, renamed, text));", flagged=True)
row("R5 a keyword no collision", UZ,
    "            if (_is_keyword(text) || core::find(&checker->universe, renamed))", "            if ((!_reversion && _is_keyword(text)) || core::find(&checker->universe, renamed))", flagged=True)
row("R6 the universe no collision", UZ,
    "            if (_is_keyword(text) || core::find(&checker->universe, renamed))", "            if (_is_keyword(text))")
row("R7 a rename by machine in an unsupported compilation", UZ,
    "            bool certain = complete && checker->model->feature == feature_t::none && !_collides", "            bool certain = complete && !_collides")
row("R8 a capital run read as one word", UZ,
    "                    bool ends_run = _is_upper(before) && at + 1 < name.length && _is_lower(name.data[at + 1]);", "                    bool ends_run = _reversion && false && _is_upper(before) && at + 1 < name.length && _is_lower(name.data[at + 1]);", flagged=True)
row("R9 a rename that leaves the case wrong offered", UZ,
    "            return starts && !core::find(made, core::text(\"__\"), &doubled);", "            return (starts || _reversion) && !core::find(made, core::text(\"__\"), &doubled);", flagged=True)
row("R10 a module path renamed", D,
    "                    _check_spelling(checker, _range(context, syntax::child(context.tree, path, name)), false); // E0207's module paths", "                    _check_name(checker, context, syntax::child(context.tree, path, name), false); // E0207's module paths")
row("R11 E1706's uses not rewritten", UZ,
    "                if (!inside && _name_token(context, node, name, &range))", "                if (!_reversion && !inside && _name_token(context, node, name, &range))", flagged=True)
row("R12 E1706's late fix by machine in an unsupported compilation", UZ,
    "            if (second._value == 0 || checker->model->feature != feature_t::none)", "            if (second._value == 0)")
row("E1 no note for a body's name", BD,
    "            _sibling_note(checker, context, name);\n            if (assignment != 0)", "            if (assignment != 0)")
row("E2 no note at the module level", D,
    "            diagnostics::report(checker->diagnostics, code_t::e0202, range, _text(checker, range));\n            _sibling_note(checker, context, name);\n        }", "            diagnostics::report(checker->diagnostics, code_t::e0202, range, _text(checker, range));\n        }")
row("E3 the program's own files as siblings", RV,
    "                    if (!core::find(&resolver->by_file, path) && !core::push(&program->sibling_files, path))", "                    if (!core::push(&program->sibling_files, path))")
row("E4 the root's directory a module's", RV,
    "described.file_count != 1 || slash == 0 || !core::equal(core::view(expected), own_path)", "described.file_count != 1 || !core::equal(core::view(expected), own_path)")
row("E5 the last sibling in path order noted, not the first", D,
    "                if (!core::find(&checker->sibling_names, key) && !core::insert(&checker->sibling_names, key, path))", "                if (!core::insert(&checker->sibling_names, key, path))")
row("E6 another module's siblings noted", D,
    "            uint32_t siblings = core::at(&program->modules, context.module).siblings;", "            uint32_t siblings = _reversion && program->sibling_directories.count > 0 ? 1 : core::at(&program->modules, context.module).siblings;", flagged=True)
row("T1 `T{}` of a scalar a struct literal", X,
    "                if (_scalar_default(checker, context, node, &value))", "                if (!_reversion && _scalar_default(checker, context, node, &value))", flagged=True)
row("T2 a field value in `T{...}` ignored", X,
    "            if (syntax::child_count(context.tree, node) != 1 || _kind(context, type_node) != syntax::node_kind_t::name)", "            if (_kind(context, type_node) != syntax::node_kind_t::name)")
row("T3 a default value not zero", X,
    "            *value = {.type = type, .value = _typed_value(checker, type, 0)};", "            *value = {.type = type, .value = _typed_value(checker, type, 1)};")
row("K1 a name bound once not recording the first import", D,
    "                _record_symbol(context, name_node, core::at(&context.side->symbols, earlier));\n", "")
row("K2 the reach without the warnings", SE,
    "            case code_t::w0201:\n", "", suite_name="spec")
row("K3 the reach without E0501", SE,
    "_within(code, code_t::e0501, code_t::e0512)", "_within(code, code_t::e0502, code_t::e0512)", suite_name="spec")
row("K4 F4's example still `math`'s", "docs/language/17-modules.md",
    "import scales { quarter, double }   # expect warning W1702 at \"double\"", "import math { quarter, double }   # expect warning W1702 at \"double\"", suite_name="spec")


# ---- 003-05-2b: AL1, the siblings read only for a note ----
LI = "pyco-script/src/diagnostics/list.cpp"
CH = "pyco-script/src/core/containers.h"
SO = "pyco-script/src/source/source.cpp"
row("N1 every sibling directory read at the check's start", D,
    "            model->first_declared = model->symbols.count;\n            return true;",
    "            for (uint32_t directory = 0; _reversion && directory < program->sibling_directories.count; directory++)\n            {\n                core::at(&checker->siblings_read, directory) = true;\n                _read_siblings(checker, directory);\n            }\n            model->first_declared = model->symbols.count;\n            return true;", flagged=True)
row("N2 a directory read again at each E0202", D,
    "            if (!core::at(&checker->siblings_read, directory))\n", "            if (!core::at(&checker->siblings_read, directory) || _reversion)\n", flagged=True)
row("N3 the source not kept in the program", RV,
    "            program->source = source;\n", "")
# ---- AL2 and its sweep: each scan per item put back, which only the suite's time limit can catch ----
row("N4 a rename's places by a scan of every recorded node", UZ,
    "            for (uint32_t index = naming->start.data[symbol._value]; index < naming->start.data[symbol._value + 1] && !checker->refused; index++)\n            {\n                const _named_t &named = naming->named.data[index];\n                source::range_t range = {};\n                if (!_name_token(_context(checker, named.file), named.node, name, &range))",
    "            PYCO_SCRIPT_UNUSED(naming);\n            const model_t *model = checker->model;\n            for (uint32_t index = 0; index < model->files.count && !checker->refused; index++)\n            for (uint32_t node = 1; node < core::at(&model->files, index).symbols.count; node++)\n            {\n                symbol_t at = core::at(&model->files, index).symbols.data[node];\n                if (at._value == 0 || (at._value != symbol._value && _also_named(model, at)._value != symbol._value))\n                {\n                    continue;\n                }\n                const _named_t named = {.file = index, .node = node};\n                source::range_t range = {};\n                if (!_name_token(_context(checker, named.file), named.node, name, &range))")
row("N5 a rename's collisions by a scan of every symbol", UZ,
    "            const symbol_row_t &row = checker->model->symbols.data[symbol._value];\n            if (row.flags & SYMBOL_EXPORTED)\n            {\n                return core::find(&taken->anywhere, renamed) != nullptr;\n            }\n            return core::find(&taken->in_module, _in_module(row.module, renamed)) != nullptr;",
    "            PYCO_SCRIPT_UNUSED(taken);\n            const model_t *model = checker->model;\n            const symbol_row_t &row = model->symbols.data[symbol._value];\n            bool everywhere = (row.flags & SYMBOL_EXPORTED) != 0;\n            for (uint32_t index = model->first_declared; index < model->symbols.count; index++)\n            {\n                const symbol_row_t &other = model->symbols.data[index];\n                if (core::equal(other.name, renamed) && (everywhere || other.module == row.module))\n                {\n                    return true;\n                }\n            }\n            return false;")
row("N6 E1706's uses by a scan of its file's recorded nodes", UZ,
    "            for (uint32_t index = naming->start.data[second._value]; index < naming->start.data[second._value + 1]; index++)\n            {\n                uint32_t node = naming->named.data[index].node;\n                if (naming->named.data[index].file != repetition.file)\n                {\n                    continue;\n                }",
    "            PYCO_SCRIPT_UNUSED(naming);\n            for (uint32_t node = 1; node < context.side->symbols.count; node++)\n            {\n                if (context.side->symbols.data[node]._value != second._value)\n                {\n                    continue;\n                }")
row("N7 W1702's list read again for each unused name", UZ,
    "            bool all = known ? *known : true;\n            for (uint32_t listed = 0; listed < count && !known; listed++)",
    "            bool all = true;\n            for (uint32_t listed = 0; listed < count; listed++)")
row("N8 an import's removal by columns", D,
    "            uint32_t start = source::line_of(checker->registry, written.start);\n            uint32_t end = source::line_of(checker->registry, written.end);",
    "            uint32_t start = source::position(checker->registry, written.start).line;\n            uint32_t end = source::position(checker->registry, written.end).line;")
row("N9 a scan of the earlier imports for each import (E1706)", D,
    "            uint32_t earlier = names == 0 ? core::at(&seen->first_qualified, slot) : core::at(&seen->first_selective, slot);",
    "            for (uint32_t before = 0; _reversion && before < index; before++)\n            {\n                uint32_t other_alias = 0;\n                uint32_t other_names = 0;\n                if (core::at(&program->imports, before).file == core::at(&program->imports, index).file)\n                {\n                    _import_forms(context, core::at(&program->imports, before).node, &other_alias, &other_names);\n                }\n                _reversion_sink = _reversion_sink + other_alias + other_names;\n            }\n            uint32_t earlier = names == 0 ? core::at(&seen->first_qualified, slot) : core::at(&seen->first_selective, slot);", flagged=True)
row("N10 a scan of the earlier imports' lists for each listed name", D,
    "                    uint32_t name_node = syntax::child(context.tree, names, listed);\n                    if (_kind(context, name_node) != syntax::node_kind_t::name || _bound_once(&seen, slot, context, true, name_node))",
    "                    uint32_t name_node = syntax::child(context.tree, names, listed);\n                    for (uint32_t before = 0; _reversion && before < index; before++)\n                    {\n                        uint32_t other_alias = 0;\n                        uint32_t other_names = 0;\n                        if (core::at(&program->imports, before).file == import.file)\n                        {\n                            _import_forms(context, core::at(&program->imports, before).node, &other_alias, &other_names);\n                        }\n                        for (uint32_t at = 0; other_names != 0 && at < syntax::child_count(context.tree, other_names); at++)\n                        {\n                            _reversion_sink = _reversion_sink + _name(context, syntax::child(context.tree, other_names, at))._value;\n                        }\n                    }\n                    if (_kind(context, name_node) != syntax::node_kind_t::name || _bound_once(&seen, slot, context, true, name_node))", flagged=True)
row("N11 a scan of its own list's earlier names for each name of a second list", D,
    "                // A name the list holds twice is added once.\n",
    "                for (uint32_t earlier = 0; _reversion && earlier < listed; earlier++)\n                {\n                    _reversion_sink = _reversion_sink + _name(context, syntax::child(context.tree, names, earlier))._value;\n                }\n                // A name the list holds twice is added once.\n", flagged=True)
row("N12 a path's file by a scan of its directory's listing", RV,
    "            core::string_view_t file = _listed(resolver, _list(resolver, parent), core::view(path));",
    "            _listing_t siblings = _list(resolver, parent);\n            core::string_view_t file = {};\n            for (uint32_t index = 0; index < siblings.count; index++)\n            {\n                core::string_view_t listed = core::at(&resolver->listed, siblings.first + index);\n                if (core::equal(listed, core::view(path)))\n                {\n                    file = listed;\n                }\n            }\n            PYCO_SCRIPT_UNUSED(&_listed);")
row("N13 a cycle's labels by a scan of every import", RV,
    "            for (uint32_t at = 0; at < graph->members.count; at++)\n            {\n                uint32_t module = core::at(&graph->members, at);\n                uint32_t begin_of = core::at(&graph->first_import, module);\n                for (uint32_t index = begin_of; index < begin_of + core::at(&graph->import_count, module); index++)\n                {\n                    const import_t &import = core::at(&program->imports, index);\n                    if (_is_edge(program, index) && core::at(&graph->member, import.module) && index != closing)",
    "            for (uint32_t at = 0; at < 1; at++)\n            {\n                for (uint32_t index = 0; index < program->imports.count; index++)\n                {\n                    const import_t &import = core::at(&program->imports, index);\n                    if (_is_edge(program, index) && core::at(&graph->member, import.module) && core::at(&graph->member, core::at(&graph->file_module, import.file)) && index != closing)")
row("N14 a scan of the earlier parameters for each parameter", D,
    "                _check_parameter_name(checker, context, function, name_node);\n",
    "                for (uint32_t before = 0; _reversion && before < parameters->count; before++)\n                {\n                    _reversion_sink = _reversion_sink + (core::equal(_row(checker, parameters->data[before]).name, _name(context, name_node)) ? 1u : 0u);\n                }\n                _check_parameter_name(checker, context, function, name_node);\n", flagged=True)
row("N15 a scan of the call's earlier arguments for each reference", K,
    "                if (variable._value != 0)\n                {\n                    passed = _exclusive(",
    "                for (uint32_t before = 0; _reversion && before < index; before++)\n                {\n                    _reversion_sink = _reversion_sink + static_cast<uint32_t>(_kind(context, syntax::child(context.tree, arguments, before)));\n                }\n                if (variable._value != 0)\n                {\n                    passed = _exclusive(", flagged=True)
row("N16 E0203's search by a scan of each open block's statements", BD,
    "                if (!core::find(&body->indexed, block.node))\n",
    "                for (uint32_t index = block.statement; _reversion && index < syntax::child_count(context.tree, block.node); index++)\n                {\n                    _reversion_sink = _reversion_sink + static_cast<uint32_t>(_kind(context, syntax::child(context.tree, block.node, index)));\n                }\n                if (!core::find(&body->indexed, block.node))\n", flagged=True)
row("N17 a body's names emptied at the cost of their capacity", BD,
    "            core::reset(&body->names);\n", "            core::clear(&body->names);\n")
row("N18 each edit checked against its fix's others", LI,
    "            fix_t *last = &list->_fixes.data[list->_fixes.count - 1];\n            core::arena_marker_t before",
    "            fix_t *last = &list->_fixes.data[list->_fixes.count - 1];\n            for (uint32_t index = list->_edits.count - last->edits.count; _reversion && index < list->_edits.count; index++)\n            {\n                _reversion_sink = _reversion_sink + list->_edits.data[index].range.start._value;\n            }\n            core::arena_marker_t before", flagged=True)
row("N19 a line's indentation by columns", Q,
    "            uint32_t at = source::line_of(parser->registry, parser->tokens[token].start);\n            core::string_view_t line = source::line_text(parser->registry, parser->tree->file, at);",
    "            source::position_t position = source::position(parser->registry, parser->tokens[token].start);\n            core::string_view_t line = source::line_text(parser->registry, position.file, position.line);")
row("N20 whether a body follows its signature by columns", Q,
    "            uint32_t line = source::line_of(parser->registry, _token(parser).start);\n            return line <= source::line_of(parser->registry, range(parser->tokens[parser->at - 1]).end) + 1;",
    "            uint32_t line = source::position(parser->registry, _token(parser).start).line;\n            return line <= source::position(parser->registry, range(parser->tokens[parser->at - 1]).end).line + 1;")
row("N21 a late import's move by columns", Q,
    "            uint32_t line = source::line_of(parser->registry, written.start);\n            core::view_t<const uint32_t> starts",
    "            uint32_t line = source::position(parser->registry, written.start).line;\n            core::view_t<const uint32_t> starts")
row("N22 where the imports end by columns", Q,
    "            uint32_t line = source::line_of(parser->registry, range(parser->tree, import).end);",
    "            uint32_t line = source::position(parser->registry, range(parser->tree, import).end).line;")
row("N23 core::reset clearing whatever it held", CH,
    "            if (map->_capacity > 4 * map->count + 16)\n            {\n                destroy(map);\n                return;\n            }\n            clear(map);",
    "            clear(map);", suite_name="core")
row("N24 line_of a line past the location's", SO,
    "            return _line(line_starts(registry, file_index), location._value - file(registry, file_index).base);",
    "            return _line(line_starts(registry, file_index), location._value - file(registry, file_index).base) + 1;", suite_name="source")
# ---- AL3: past the limit, a warning dropped and the next error E9905 ----
row("N25 a warning past the limit made E9905", LI,
    "                bool first_past = list->_reported == DIAGNOSTIC_MAXIMUM_COUNT && code_severity(code) == severity_t::error;",
    "                bool first_past = list->_reported == DIAGNOSTIC_MAXIMUM_COUNT;", suite_name="diagnostics")
row("N26 an error past the limit dropped, no E9905", LI,
    "                bool first_past = list->_reported == DIAGNOSTIC_MAXIMUM_COUNT && code_severity(code) == severity_t::error;",
    "                bool first_past = false && list->_reported == DIAGNOSTIC_MAXIMUM_COUNT && code_severity(code) == severity_t::error;", suite_name="diagnostics")
row("N25s a warning past the limit made E9905, the semantic suite", LI,
    "                bool first_past = list->_reported == DIAGNOSTIC_MAXIMUM_COUNT && code_severity(code) == severity_t::error;",
    "                bool first_past = list->_reported == DIAGNOSTIC_MAXIMUM_COUNT;")
# ---- AL4 ----
row("N27 a word not ended after a digit (O2b)", UZ,
    "                    bool after_word = _is_lower(before) || _is_digit(before);", "                    bool after_word = _is_lower(before) || (_is_digit(before) && false);")
row("N28 an exported name's collisions in its own module alone (O3)", UZ,
    "            if (row.flags & SYMBOL_EXPORTED)\n            {\n                return core::find(&taken->anywhere, renamed) != nullptr;\n            }",
    "            if (false)\n            {\n                return core::find(&taken->anywhere, renamed) != nullptr;\n            }")
row("N29 a node that does not spell the name kept machine (O4, which M3 cannot reach)", UZ,
    "                    complete = false;\n                    continue;", "                    continue;")
row("N30 an import's path slotted without its file", D,
    "            const uint32_t *known = kept ? core::find(&seen->slots, _pair(first_of_file, dotted._value)) : nullptr;",
    "            const uint32_t *known = kept ? core::find(&seen->slots, _pair(0, dotted._value)) : nullptr;")
# ---- AL5: rendering costs a bounded size per diagnostic ----
RT = "pyco-script/src/diagnostics/render_text.cpp"
row("N31 a column counted from its line's start, marks unread", SO,
    "            bool marked = mark.offset <= offset && mark.offset >= line_start;", "            bool marked = false && mark.offset <= offset && mark.offset >= line_start;")
row("N32 the excerpt the whole line", RT,
    "            uint32_t from = before > SHOWN_BYTES ? _character_after(line, before - SHOWN_BYTES, before) : 0;\n            uint32_t to = before < line.length && line.length - before > SHOWN_BYTES ? _character_start(line, before + SHOWN_BYTES) : line.length;",
    "            uint32_t from = 0;\n            uint32_t to = line.length;\n            PYCO_SCRIPT_UNUSED(&_character_after);")
row("N33 a mark's column one short", SO,
    "                        marks[block++] = {.offset = at, .column = counted};", "                        marks[block++] = {.offset = at, .column = counted > 0 ? counted - 1 : 0};", suite_name="source")
row("N34 a mark at a line's end with that line's count", SO,
    "                        counted++;\n                    }\n                }\n            }\n            return true;",
    "                        counted++;\n                    }\n                }\n                while (_reversion && block < blocks && end < text.length && end >= block * COLUMN_MARK_SPACING)\n                {\n                    marks[block++] = {.offset = end, .column = counted};\n                }\n            }\n            return true;", flagged=True, suite_name="source")
row("N35 an edit's text shown whole", RT,
    "            if (text.length <= SHOWN_BYTES)\n            {\n                _append_escaped(writer, text);", "            if (true)\n            {\n                _append_escaped(writer, text);", suite_name="diagnostics")


# ---- 003-06-1: Found 3, core's one evaluator ----
EV = "pyco-script/src/core/evaluate.cpp"
row("EV1 a signed result's bits zero-extended", EV,
    "            else if constexpr (scalar_traits_t<T>::is_signed)\n            {\n                return static_cast<uint64_t>(static_cast<int64_t>(value));\n            }",
    "            else if constexpr (scalar_traits_t<T>::is_signed)\n            {\n                return static_cast<uint64_t>(static_cast<typename scalar_traits_t<T>::unsigned_t>(value));\n            }", suite_name="core")
row("EV2 int8 read as int16", EV,
    "            case scalar_kind_t::int8:\n                return F<int8_t>::run(arguments...);", "            case scalar_kind_t::int8:\n                return F<int16_t>::run(arguments...);", suite_name="core")
row("EV3 a shift's count read in the value's kind", EV,
    "return _by_kind<_shift_t>(kind, scalar_trap_t::none, operation, operands.data[0], other, operands.data[1], result);",
    "return _by_kind<_shift_t>(kind, scalar_trap_t::none, operation, operands.data[0], kind, operands.data[1], result);", suite_name="core")
row("EV4 a conversion's trap dropped", EV,
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = _to_bits(converted);\n                            }\n                            return trap;",
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = _to_bits(converted);\n                            }\n                            return scalar_trap_t::none;", suite_name="core")
row("EV4s a conversion's trap dropped, the spec suite", EV,
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = _to_bits(converted);\n                            }\n                            return trap;",
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = _to_bits(converted);\n                            }\n                            return scalar_trap_t::none;", suite_name="spec")
row("EV5 `|` evaluated as `&`", EV,
    "(operation == operation_t::bit_or ? static_cast<unsigned_t>(first | second)", "(operation == operation_t::bit_or ? static_cast<unsigned_t>(first & second)", suite_name="core")
row("EV6 the folder's `-` evaluated as `+`", G,
    "            case _operator_t::subtract:\n                return core::operation_t::subtract;", "            case _operator_t::subtract:\n                return core::operation_t::add;")
row("EV7 a built-in's second kind none but for a rotation's", G,
    "same(second_type, TYPE_NONE) ? type : second_type", "second_type")
row("EV8 a float32's bits always finite", EV,
    "                return (bits & 0x7F800000u) != 0x7F800000u;", "                return true;", suite_name="core")
row("EV8s a float32's bits always finite, the semantic suite", EV,
    "                return (bits & 0x7F800000u) != 0x7F800000u;", "                return true;")
row("EV9 `<` evaluated as `<=`", EV,
    "                case operation_t::less:\n                    holds = left < right;", "                case operation_t::less:\n                    holds = left <= right;", suite_name="core")
# ---- Found 1: the model's entry ----
row("EN1 the entry named whatever its signature", D,
    "checker->model->entry = same(row.type, TYPE_ERROR) ? symbol_t{0} : *found;", "checker->model->entry = *found;")
row("EN2 the entry never named", D,
    "checker->model->entry = same(row.type, TYPE_ERROR) ? symbol_t{0} : *found;", "PYCO_SCRIPT_UNUSED(found);")
row("EN2s the entry never named, the spec suite", D,
    "checker->model->entry = same(row.type, TYPE_ERROR) ? symbol_t{0} : *found;", "PYCO_SCRIPT_UNUSED(found);", suite_name="spec")
# ---- G1 and G2: what the IR builder reads ----
row("G1 a chain's folded prefix not kept", X,
    "            if (left_untyped && left.chain != 0)\n", "            if (false && left_untyped && left.chain != 0)\n")
row("G1i a chain's folded prefix not kept, the IR suite", X,
    "            if (left_untyped && left.chain != 0)\n", "            if (false && left_untyped && left.chain != 0)\n", suite_name="ir")
row("G1b a chain's lone untyped first operand adapted at no node", X,
    ".node = index == 1 ? first : 0, .range = _span(start, _range(context, syntax::child(context.tree, node, index - 1))), .chain",
    ".node = 0, .range = _span(start, _range(context, syntax::child(context.tree, node, index - 1))), .chain")
row("G2 an untyped shift count left untyped", X,
    "            if (same(count.operand.type, TYPE_UNTYPED_INTEGER) && _adapt(", "            if (false && same(count.operand.type, TYPE_UNTYPED_INTEGER) && _adapt(")
row("G2i an untyped shift count left untyped, the IR suite", X,
    "            if (same(count.operand.type, TYPE_UNTYPED_INTEGER) && _adapt(", "            if (false && same(count.operand.type, TYPE_UNTYPED_INTEGER) && _adapt(", suite_name="ir")
# ---- Found 9: E9908 ----
IB = "pyco-script/src/ir/builder.cpp"
IH = "pyco-script/src/ir/ir.h"
IV = "pyco-script/src/ir/verifier.cpp"
IN = "tests/interpreter/interpreter.cpp"
row("L1 no limit", IB, "            if (builder->counted > builder->limit)\n", "            if (false && builder->counted > builder->limit)\n", suite_name="ir")
row("L2 a join's recorded values not counted", IB, "            _limit(builder, builder->snapshots.count - first);\n", "", suite_name="ir")
row("L3 a function past the limit built anyway", IB,
    "            if (limited)\n            {\n                _clear(function);",
    "            if (limited)\n            {\n                function->built = true;", suite_name="ir")
row("L4 E9908 at the function's end of name", IB,
    "                diagnostics::report(diagnostics, code_t::e9908, function->name);",
    "                diagnostics::report(diagnostics, code_t::e9908, {.start = function->name.end, .end = function->name.end});", suite_name="ir")
row("L5 no operands for a byte of source", IH,
    "constexpr uint32_t FUNCTION_OPERANDS_PER_BYTE = 32;", "constexpr uint32_t FUNCTION_OPERANDS_PER_BYTE = 0;", suite_name="ir")
# ---- the builder (R4, R5) ----
row("BU1 a parameter for every slot, agreed or not", IB,
    "                if (agreed._value == 0)\n                {\n                    type_t type = position < row.extras", "                if (true)\n                {\n                    type_t type = position < row.extras", suite_name="ir")
row("BU2 a join restoring no slot", IB,
    "            for (uint32_t index = 0; index < row.slots.count; index++)\n            {\n                core::at(&builder->values, core::at(&builder->written_slots, row.slots.first + index)) = core::at(&builder->positions, row.extras + index);\n            }\n",
    "", suite_name="ir")
row("BU3 a `&mutable` argument no write in the pre-walk", IB,
    "            if (kind == node_kind_t::mutable_argument)\n            {\n                _write(builder, _slot(builder, _symbol(builder, _child(builder, node, 0))));\n                return;\n            }",
    "            if (kind == node_kind_t::mutable_argument)\n            {\n                return;\n            }", suite_name="ir")
row("BU4 a range advanced with a checked add", IB,
    "value_t next = _binary_operation(builder, opcode_t::wrapping_add, current,", "value_t next = _binary_operation(builder, opcode_t::add, current,", suite_name="ir")
row("BU4s a range advanced with a checked add, the spec suite", IB,
    "value_t next = _binary_operation(builder, opcode_t::wrapping_add, current,", "value_t next = _binary_operation(builder, opcode_t::add, current,", suite_name="spec")
row("BU5 `..=` left as `..<` is", IB,
    "inclusive ? opcode_t::equal : opcode_t::less, inclusive ? current : next, last,", "opcode_t::less, next, last,", suite_name="ir")
row("BU6 a `for` with no step", IB,
    "            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);\n", "", suite_name="spec")
row("BU7 a `while`'s condition counted as an iteration too", IB,
    "            uint32_t body = header;\n            if (!endless)\n",
    "            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, _keyword(builder, node));\n            uint32_t body = header;\n            if (!endless)\n", suite_name="ir")
row("BU8 a call's write-backs dropped", IB,
    "                    core::at(&builder->values, slot) = {first + declared + write_back};\n", "                    PYCO_SCRIPT_UNUSED(slot);\n", suite_name="spec")
row("BU9 an exit entering a block's first cleanup", IB,
    "            return core::at(&builder->defers, row.first_defer + row.defer_count - 1).cleanup;", "            return core::at(&builder->defers, row.first_defer).cleanup;", suite_name="spec")
row("BU10 a labelled jump to the innermost loop", IB,
    "loop = labelled == 0 || core::at(&builder->loops, index - 1).node == labelled ? index - 1 : UINT32_MAX;", "PYCO_SCRIPT_UNUSED(labelled);\n                loop = index - 1;", suite_name="ir")
row("BU11 `while true` not endless", IB,
    "            bool endless = condition == 0 || (folded._value != 0 && semantic::constant(builder->model, folded).bits == 1);", "            PYCO_SCRIPT_UNUSED(folded);\n            bool endless = condition == 0;", suite_name="ir")
row("BU12 a chain's exits not recorded", IB,
    "            _edge_to_join(builder, edge, cleanup, value_t{0});\n            _mark_exits(builder, from, _join_region(builder, cleanup), REGION_EXIT_DEFER);",
    "            _edge_to_join(builder, edge, cleanup, value_t{0});\n            PYCO_SCRIPT_UNUSED(from);", suite_name="ir")
row("BU13 a return's exits not recorded", IB,
    "            while (region != 0 && !_stopped(builder))\n            {\n                core::at(&builder->function->regions, region).exits |= REGION_EXIT_RETURN;",
    "            while (false && region != 0 && !_stopped(builder))\n            {\n                core::at(&builder->function->regions, region).exits |= REGION_EXIT_RETURN;", suite_name="ir")
row("BU14 a labelled jump past a loop not recorded", IB,
    "loop + 1 == builder->loops.count ? 0 : REGION_EXIT_JUMP, from);", "0, from);", suite_name="ir")
row("BU15 an operator's trap at its chain", IB,
    "accumulated = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), accumulated, right, type, _token_range(builder, written));",
    "accumulated = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), accumulated, right, type, _range(builder, node));", suite_name="ir")
row("BU16 an assert's trap at its condition", IB,
    "            value_t condition = _value(builder, _argument_node(builder, _child(builder, arguments, 0)));\n            source::range_t range = _range(builder, node);",
    "            value_t condition = _value(builder, _argument_node(builder, _child(builder, arguments, 0)));\n            PYCO_SCRIPT_UNUSED(node);\n            source::range_t range = _range(builder, _argument_node(builder, _child(builder, arguments, 0)));", suite_name="ir")
row("BU17 a conversion's trap at its argument", IB,
    "            return _unary_operation(builder, opcode, value, to, _range(builder, node));", "            return _unary_operation(builder, opcode, value, to, _range(builder, argument));", suite_name="ir")
row("BU18 `||` deciding on `false`", IB,
    "                _branch(builder, operand, merge, !conjunction, decided, range);", "                _branch(builder, operand, merge, conjunction, decided, range);", suite_name="ir")
row("BU19 each target assigned as its value is", IB,
    "                _push(builder, &builder->scratch, _value(builder, _child(builder, expressions, index)));\n            }",
    "                _push(builder, &builder->scratch, _value(builder, _child(builder, expressions, index)));\n                if (index < targets)\n                {\n                    _assign(builder, _child(builder, names, index), core::at(&builder->scratch, base + index));\n                }\n            }", suite_name="ir")
row("BU20 a `defer` never registered", IB,
    "            if (builder->scopes.count == 0)\n            {\n                return;\n            }\n            uint32_t scope = builder->scopes.count - 1;",
    "            if (builder->scopes.count == 0 || true)\n            {\n                return;\n            }\n            uint32_t scope = builder->scopes.count - 1;", suite_name="spec")
# ---- the interpreter (R10) and the limits as V14 counts them (R5) ----
row("I1 a call's step before its depth", IN,
    "                    if (machine.frames.count + 1 > limits.recursion_limit)\n                    {\n                        _trapped(outcome, ir::trap_t::stack_overflow, row.range, frame->function);\n                        break;\n                    }\n                    if (++outcome->steps > limits.step_budget)\n                    {\n                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);\n                        break;\n                    }",
    "                    if (++outcome->steps > limits.step_budget)\n                    {\n                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);\n                        break;\n                    }\n                    if (machine.frames.count + 1 > limits.recursion_limit)\n                    {\n                        _trapped(outcome, ir::trap_t::stack_overflow, row.range, frame->function);\n                        break;\n                    }", suite_name="ir")
row("I2 the entry no step", IN, "            outcome->steps = 1;\n", "            outcome->steps = 0;\n", suite_name="ir")
row("I3 the entry no level", IN, "                    if (machine.frames.count + 1 > limits.recursion_limit)", "                    if (machine.frames.count > limits.recursion_limit)", suite_name="ir")
row("I4 an edge's arguments moved one by one", IN,
    "            for (uint32_t index = 0; index < row.argument_count; index++)\n            {\n                if (!core::push(&machine->moved, _read(machine, *frame, function.arguments.data[row.first_argument + index])))\n                {\n                    return false;\n                }\n            }\n            for (uint32_t index = 0; index < row.argument_count; index++)\n            {\n                machine->values.data[frame->base + target.first_parameter + index] = machine->moved.data[index];\n            }",
    "            for (uint32_t index = 0; index < row.argument_count; index++)\n            {\n                machine->values.data[frame->base + target.first_parameter + index] = _read(machine, *frame, function.arguments.data[row.first_argument + index]);\n            }", suite_name="ir")
# ---- the verifier (R6) ----
row("V1 no dominance check", IV,
    "kept = kept && _order(&verifier) && _dominators(&verifier) && _check_dominance(&verifier) && _check_regions(&verifier);",
    "kept = kept && _order(&verifier) && _dominators(&verifier) && (_reversion || _check_dominance(&verifier)) && _check_regions(&verifier);", flagged=True, suite_name="ir")
row("V2 an unrecorded exit admitted", IV,
    "                    if (!_recorded(function, from, function->blocks.data[target].region, deferred ? REGION_EXIT_DEFER : REGION_EXIT_JUMP))",
    "                    if (false && !_recorded(function, from, function->blocks.data[target].region, deferred ? REGION_EXIT_DEFER : REGION_EXIT_JUMP))", suite_name="ir")
row("V3 steps not counted", IV, "            if (steps != loops)\n", "            if (false && steps != loops)\n", suite_name="ir")
row("V4 a value's type not its operation's", IV,
    "                    if (!same(_type(function, operands[index]), result) || !_of_types(info.operand_types, result))",
    "                    if (false && (!same(_type(function, operands[index]), result) || !_of_types(info.operand_types, result)))", suite_name="ir")
row("V5 a constant's bits not checked", IV, "                if (!canonical)\n", "                if (false && !canonical)\n", suite_name="ir")
# ---- the spec runner's run (R10) ----
row("RU1 a value tag met by any value", SE,
    "                *met = kept && core::equal(core::view(&written), expected.text);", "                *met = kept;", suite_name="spec")
row("RU2 a trap tag met on any line", SE,
    "            *met = file == expected.file && position.line == _line_in(specification->files.data[expected.file].text, expected.at);", "            PYCO_SCRIPT_UNUSED(specification);\n            PYCO_SCRIPT_UNUSED(&_line_in);\n            *met = file == expected.file;", suite_name="spec")
row("RU3 the run never judged", SE,
    "            compared = compared && compiled && compare_run(specification, example, &judgement->compiled, &judgement->comparison);", "            compared = compared && compiled;", suite_name="spec")
row("RU4 E9908's row gone from the catalogue", "docs/language/diagnostics.md",
    "| E9908 | A function whose intermediate form", "| E9909 | A function whose intermediate form", suite_name="spec")


# ---- 003-06-1b: AM1, the verifier's dominators ----
_verifier_text = open(IV, encoding="utf-8").read()
# `find`, not `index`: 005-01-2 moved these dominators to core/dominators.cpp, and its rows rewrite V6 to V9 there.
_lt_start = _verifier_text.find("            uint32_t *semi = verifier->semi.data;\n")
_lt_end = _verifier_text.find("                dominator[verifier->vertex.data[w]] = verifier->vertex.data[immediate[w]];\n            }\n") + len("                dominator[verifier->vertex.data[w]] = verifier->vertex.data[immediate[w]];\n            }\n")
CHK = """            // Cooper, Harvey and Kennedy's walks put back: a postorder of their own, then the fixed point.
            PYCO_SCRIPT_UNUSED(&_evaluate);
            uint32_t *dominator = verifier->dominator.data;
            core::array_t<uint32_t> post = {.allocator = verifier->program->allocator};
            core::array_t<uint32_t> order = {.allocator = verifier->program->allocator};
            core::array_t<uint32_t> walk = {.allocator = verifier->program->allocator};
            bool kept = _fill(verifier, &post, blocks, UINT32_MAX) && core::push(&walk, 0u) && core::push(&walk, 0u);
            uint32_t *seen = verifier->semi.data;
            seen[0] = 1;
            uint32_t counted = 0;
            while (kept && walk.count > 0)
            {
                uint32_t block = walk.data[walk.count - 2];
                uint32_t next = walk.data[walk.count - 1];
                const instruction_t &terminator = _terminator(verifier->function, block);
                if (next < terminator.edge_count)
                {
                    walk.data[walk.count - 1]++;
                    uint32_t target = verifier->function->edges.data[terminator.first_edge + next].target;
                    if (seen[target] == 0)
                    {
                        seen[target] = 1;
                        kept = core::push(&walk, target) && core::push(&walk, 0u);
                    }
                    continue;
                }
                post.data[block] = counted++;
                kept = core::push(&order, block);
                walk.count -= 2;
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                dominator[block] = UINT32_MAX;
            }
            dominator[0] = 0;
            for (bool changed = kept; changed;)
            {
                changed = false;
                for (uint32_t index = order.count - 1; index > 0; index--)
                {
                    uint32_t block = order.data[index - 1];
                    uint32_t chosen = UINT32_MAX;
                    for (uint32_t edge = verifier->first_predecessor.data[block]; edge < verifier->first_predecessor.data[block + 1]; edge++)
                    {
                        uint32_t predecessor = verifier->predecessors.data[edge];
                        if (dominator[predecessor] == UINT32_MAX)
                        {
                            continue;
                        }
                        if (chosen == UINT32_MAX)
                        {
                            chosen = predecessor;
                            continue;
                        }
                        uint32_t first = predecessor;
                        uint32_t second = chosen;
                        while (first != second)
                        {
                            while (post.data[first] < post.data[second])
                            {
                                first = dominator[first];
                            }
                            while (post.data[second] < post.data[first])
                            {
                                second = dominator[second];
                            }
                        }
                        chosen = first;
                    }
                    if (dominator[block] != chosen)
                    {
                        dominator[block] = chosen;
                        changed = true;
                    }
                }
            }
            core::destroy(&post);
            core::destroy(&order);
            core::destroy(&walk);
            if (!kept)
            {
                return _refused(verifier);
            }
"""
row("V6 Cooper, Harvey and Kennedy's dominators put back", IV, _verifier_text[_lt_start:_lt_end], CHK, suite_name="ir")
row("V7 no path compression", IV, "                ancestor[at] = ancestor[above];\n", "", suite_name="ir")
row("V8 each semidominator taken as its parent", IV,
    "                    semi[w] = semi[u] < semi[w] ? semi[u] : semi[w];", "                    semi[w] = verifier->parent.data[w];", suite_name="ir")
row("V9 the immediate dominators' last step skipped", IV, "                    immediate[w] = immediate[immediate[w]];\n", "", suite_name="ir")
row("V10 a repeated case admitted", IV,
    "                    if (verifier->stack.data[index] == verifier->stack.data[index - 1])", "                    if (false && verifier->stack.data[index] == verifier->stack.data[index - 1])", suite_name="ir")



# ---- 003-06-2: the passes (R7), capabilities (R8), the O0 and optimized comparison (R12) and the table (G3) ----
IP = "pyco-script/src/ir/passes.cpp"
IA = "pyco-script/src/ir/capabilities.cpp"
IO = "pyco-script/src/ir/operations.inc"
IT = "tests/interpreter/interpreter.cpp"

# SCCP
row("SC1 a trapping operation folded though it traps", IP,
    "&result) != core::scalar_trap_t::none)", "&result) != core::scalar_trap_t::none && !_reversion)", flagged=True, suite_name="ir")
row("SC1s a trapping operation folded though it traps, the spec", IP,
    "&result) != core::scalar_trap_t::none)", "&result) != core::scalar_trap_t::none && !_reversion)", flagged=True, suite_name="spec")
row("SC2 a branch on a constant marks its other edge", IP,
    "_mark(pass, row.first_edge + (pass->bits.data[operands[0]._value] != 0 ? 0 : 1));", "_mark(pass, row.first_edge + (pass->bits.data[operands[0]._value] != 0 ? 1 : 0));", suite_name="ir")
row("SC3 a join keeps the first constant it meets", IP,
    "if (state == _lattice_t::constant && *current == static_cast<uint8_t>(_lattice_t::constant) && pass->bits.data[value] == bits)",
    "if (state == _lattice_t::constant && *current == static_cast<uint8_t>(_lattice_t::constant))", suite_name="ir")
row("SC4 the entry's parameters unknown, not varying", IP,
    "                    pass.state.data[entry.first_parameter + index] = static_cast<uint8_t>(_lattice_t::varying);\n", "", suite_name="ir")
row("SC5 a switch on a constant marks its last edge", IP,
    "                        taken = function->values.data[operands[index]._value].bits == pass->bits.data[operands[0]._value] ? index - 1 : taken;\n", "", suite_name="ir")

# CFG simplification
row("CF1 R2's merge rule ignores the regions' blocks", IP, "if (alone && together && predecessor != block && !pass.special.data[block])", "if (alone && together && predecessor != block)", suite_name="ir")
row("CF1s R2's merge rule ignores the regions' blocks, the spec", IP, "if (alone && together && predecessor != block && !pass.special.data[block])", "if (alone && together && predecessor != block)", suite_name="spec")
row("CF2 a loop whose body went kept", IP, "                    dissolved = dissolved || !pass.reached.data[row.body];\n", "", suite_name="ir")
row("CF3 a folded selection kept", IP,
    "                    dissolved = dissolved || rewrite->taken.data[terminator] != UINT32_MAX || function->instructions.data[terminator].opcode == opcode_t::jump;\n", "                    PYCO_SCRIPT_UNUSED(terminator);\n", suite_name="ir")
row("CF4 blocks merged across regions", IP, "if (alone && together && predecessor != block", "if (alone && (together || _reversion) && predecessor != block", flagged=True, suite_name="ir")
row("CF5 a block of one edge takes its first argument for every parameter", IP,
    "rewrite->becomes.data[parameter] = {.value = function->arguments.data[row.first_argument + index]._value", "rewrite->becomes.data[parameter] = {.value = function->arguments.data[row.first_argument]._value", suite_name="ir")
row("CF6 a branch on a constant folded to its other edge", IP,
    "rewrite->taken.data[terminator] = function->values.data[operands[0]._value].bits != 0 ? 0 : 1;", "rewrite->taken.data[terminator] = function->values.data[operands[0]._value].bits != 0 ? 1 : 0;", suite_name="ir")
row("CF7 a switch on a constant folded to its last edge", IP,
    "                        taken = function->values.data[operands[index]._value].bits == function->values.data[operands[0]._value].bits ? index - 1 : taken;\n", "", suite_name="ir")

# Copy propagation
# CP1 keeps a parameter's first value when a second, other one meets it. (An earlier form deleted the move to "itself"
# and kept the push after it, so the pass re-queued without end: the mutant's own loop, not the code's.)
row("CP1 a parameter of two values taken as its first", IP,
    "if (*state == static_cast<uint8_t>(_copy_t::one) && pass->value.data[parameter] == passed)", "if (*state == static_cast<uint8_t>(_copy_t::one))", suite_name="ir")
row("CP3 the entry's parameters taken as copies", IP,
    "return row.kind == value_kind_t::parameter && row.owner != 0;", "return row.kind == value_kind_t::parameter;", suite_name="ir")

# DCE
row("DC1 operations that may trap are no roots", IP,
    "if (is_terminator(opcode) || has_effect(opcode))", "if (is_terminator(opcode) || opcode == opcode_t::step || opcode == opcode_t::call)", suite_name="ir")
row("DC1s operations that may trap are no roots, the spec", IP,
    "if (is_terminator(opcode) || has_effect(opcode))", "if (is_terminator(opcode) || opcode == opcode_t::step || opcode == opcode_t::call)", suite_name="spec")
row("DC2 calls are no roots", IP,
    "if (is_terminator(opcode) || has_effect(opcode))", "if (is_terminator(opcode) || (has_effect(opcode) && opcode != opcode_t::call))", suite_name="ir")
row("DC3 steps are no roots", IP,
    "if (is_terminator(opcode) || has_effect(opcode))", "if (is_terminator(opcode) || (has_effect(opcode) && opcode != opcode_t::step))", suite_name="ir")
row("DC4 a used parameter's arguments not followed", IP,
    "                        pass.refused = pass.refused || !core::push(&pass.values, function->arguments.data[edge.first_argument + row.index]._value);\n",
    "                        PYCO_SCRIPT_UNUSED(edge);\n", suite_name="ir")

# The rebuild
row("RB1 successors in reverse order", IP, "_edge_at(rewrite, row, terminator, count - 1 - next)", "_edge_at(rewrite, row, terminator, next)", suite_name="ir")
row("RB2 a merge's dispatch flag dropped", IP,
    "block.flags = (row.flags & BLOCK_CLEANUP) | (old->blocks.data[last].flags & BLOCK_DISPATCH);", "block.flags = (row.flags & BLOCK_CLEANUP) | (_reversion ? 0u : (old->blocks.data[last].flags & BLOCK_DISPATCH));", flagged=True, suite_name="ir")
row("RB3 a dropped parameter's arguments kept", IP,
    "                if (rebuild->rewrite->dropped.data[target.first_parameter + index])\n", "                if (!_reversion && rebuild->rewrite->dropped.data[target.first_parameter + index])\n", flagged=True, suite_name="ir")
row("RB4 a refused rebuild swapped in", IP,
    """            kept = kept && _resolve(&rebuild) && _order(&rebuild) && _number(&rebuild) && _emit(&rebuild);
            if (kept)""",
    """            kept = kept && _resolve(&rebuild) && _order(&rebuild) && _number(&rebuild) && _emit(&rebuild);
            if (kept || _reversion)""", flagged=True, suite_name="ir")

# The table (G3)
row("OP1 divide's trap kinds emptied", IO,
    "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide)", "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, 0, divide)", suite_name="ir")
row("OP1s divide's trap kinds emptied, the spec", IO,
    "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide)", "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, 0, divide)", suite_name="spec")
row("OP2 divide's division_by_zero dropped", IO,
    "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide)", "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, TRAP_INTEGER_OVERFLOW, divide)", suite_name="ir")
row("OP2s divide's division_by_zero dropped, the spec", IO,
    "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide)", "PYCO_SCRIPT_OPERATION(divide, \"divide\", binary, integers, TRAP_INTEGER_OVERFLOW, divide)", suite_name="spec")

# Capabilities (R8)
row("CA1 recursion only a call of its own function", IA,
    "capabilities |= callee == function || check->component.data[callee] == check->component.data[function] ? CAPABILITY_RECURSION : 0;",
    "capabilities |= callee == function ? CAPABILITY_RECURSION : 0;", suite_name="ir")
row("CA2 a finished callee's low link not taken", IA,
    "                        check->low.data[caller] = check->low.data[function] < check->low.data[caller] ? check->low.data[function] : check->low.data[caller];\n", "                        PYCO_SCRIPT_UNUSED(caller);\n", suite_name="ir")
row("CA3 the regions' exits not read", IA,
    "            for (uint32_t region = 0; region < row.regions.count; region++)", "            for (uint32_t region = 0; region < row.regions.count && !_reversion; region++)", flagged=True, suite_name="ir")
row("CA4 edges' arguments' types not read", IA,
    "                for (uint32_t edge = held.first_edge; edge < held.first_edge + held.edge_count; edge++)", "                for (uint32_t edge = held.first_edge; edge < held.first_edge; edge++)", suite_name="ir")

# Two runs alike (V5, R5)
row("IS1 steps not compared", IT, "            if (first->steps != second->steps)", "            if (false)", suite_name="ir")
row("IS2 a trap's range not compared", IT,
    "(first->function != second->function || first->range.start._value != second->range.start._value || first->range.end._value != second->range.end._value)", "(first->function != second->function)", suite_name="ir")
row("IS3 the depth not compared", IT, "            if (first->deepest != second->deepest)", "            if (false)", suite_name="ir")

# A cost row: a block's predecessor found by a scan of every block, quadratic in an `else if` chain's blocks.
row("CF8 a block of one edge's predecessor found by a scan", IP,
    "                uint32_t predecessor = pass.from.data[block];\n",
    """                uint32_t predecessor = NO_BLOCK;
                for (uint32_t from = 0; from < blocks && predecessor == NO_BLOCK; from++)
                {
                    const instruction_t &held = function->instructions.data[_terminator(function, from)];
                    predecessor = edge >= held.first_edge && edge < held.first_edge + held.edge_count ? from : NO_BLOCK;
                }
""", suite_name="ir")

# ---- 003-06-2b: the audit's AN1-AN5, each the auditor's reversion, and the case written for it ----
PS = "pyco-script/src/ir/passes.cpp"
row("AN1 a parameter lowered to itself not met again", PS,
    """                *state = static_cast<uint8_t>(_copy_t::itself);
            }
            pass->refused""",
    """                *state = static_cast<uint8_t>(_copy_t::itself);
                return;
            }
            pass->refused""", suite_name="ir")
row("AN2 replacements resolved one step only", PS,
    """                core::clear(&rebuild->stack);
                uint32_t at = value;
                _becomes_t end = {};
""",
    """                if (_reversion)
                {
                    const _becomes_t &step = rebuild->rewrite->becomes.data[value];
                    uint32_t to = step.constant ? value : step.value;
                    rebuild->resolved.data[value] = old->values.data[to].kind == value_kind_t::constant ? _becomes_t{.value = to, .constant = true, .bits = old->values.data[to].bits}
                                                    : step.constant ? _becomes_t{.value = value, .constant = true, .bits = step.bits}
                                                                    : _becomes_t{.value = to, .constant = false, .bits = 0};
                    state[value] = static_cast<uint8_t>(_resolved_t::yes);
                    continue;
                }
                core::clear(&rebuild->stack);
                uint32_t at = value;
                _becomes_t end = {};
""", flagged=True, suite_name="ir")
row("AN3 a shift's count read with the value's kind", PS,
    "other = scalar_kind(function->values.data[operands[1]._value].type);",
    "other = kind;", suite_name="ir")
row("AN4 assertion_failed not one of the traps capability's kinds", "pyco-script/src/ir/capabilities.cpp",
    "TRAP_CONVERSION_OUT_OF_RANGE | TRAP_ASSERTION_FAILED;",
    "TRAP_CONVERSION_OUT_OF_RANGE;", suite_name="ir")
row("AN5 no verifier after each pass", PS,
    "verified_t verified = verify(program, function, &found);",
    "verified_t verified = false ? verify(program, function, &found) : verified_t::held;", suite_name="ir")

# ---- 003-07-1: the owed items, the five early defects, the syntax work, and the bytecode ----
TT = "tests/test/test.cpp"
VF = "pyco-script/src/ir/verifier.cpp"
PS = "pyco-script/src/ir/passes.cpp"
BU = "pyco-script/src/ir/builder.cpp"
SE_ = "tests/spec/expectations.cpp"
TK = "pyco-script/src/syntax/tokens.inc"
PA = "pyco-script/src/syntax/parser.cpp"
BO = "pyco-script/src/semantic/bodies.cpp"
EX = "pyco-script/src/semantic/expressions.cpp"
UV = "pyco-script/src/semantic/universe.cpp"
DE = "pyco-script/src/semantic/declarations.cpp"
OI = "pyco-script/src/bytecode/opcodes.inc"
OC = "pyco-script/src/bytecode/opcodes.cpp"
PR = "pyco-script/src/bytecode/program.cpp"
BH = "pyco-script/src/bytecode/bytecode.h"
DS = "pyco-script/src/bytecode/disassembler.cpp"
EV = "tests/evaluator/evaluator.cpp"
# The owed items.
row("WT1 the whole run not timed", TT,
    "least[phase_count] = whole < least[phase_count] ? whole : least[phase_count];",
    "least[phase_count] = 0.0 * whole;", suite_name="runner")
row("VR1 a verifier's refusal taken as a violation", VF,
    "return kept ? verified_t::held : verifier.refused ? verified_t::refused\n                                                              : verified_t::violated;",
    "return kept ? verified_t::held : verified_t::violated;", suite_name="ir")
row("VR2 a pass's refusal taken as a violation", PS,
    """                if (!run_pass(program, function, pass))
                {
                    return verified_t::refused;""",
    """                if (!run_pass(program, function, pass))
                {
                    return verified_t::violated;""", suite_name="ir")
row("VR3 the spec runner's refusal in the passes made internal", SE_,
    """                ir::verified_t verified = ir::optimize(&compiled->ir, function, &compiled->internal);
                if (verified != ir::verified_t::held)
                {
                    return verified == ir::verified_t::violated;""",
    """                ir::verified_t verified = ir::optimize(&compiled->ir, function, &compiled->internal);
                if (verified != ir::verified_t::held)
                {
                    return true;""", suite_name="spec")
# The five early defects, each put back.
row("D1 a refused parameter type lost in declare", BU,
    "kept = kept && core::push(&ir->types, type_of(result));",
    "kept = core::push(&ir->types, type_of(result));", suite_name="ir")
row("D2 a refused instruction's index returned", BU,
    """            if (_stopped(builder))
            {
                // A push refused, here or before: the instruction may not be there for a caller to read.
                return UINT32_MAX;
            }
            core::at(&function->blocks, builder->current).instruction_count++;
            _limit(builder, operand_count);
            return instruction;""",
    """            if (!_stopped(builder))
            {
                core::at(&function->blocks, builder->current).instruction_count++;
            }
            _limit(builder, operand_count);
            return instruction;""", suite_name="ir")
row("D3 optimize's prefix written before every verify", PS,
    "                verified_t verified = verify(program, function, &found);",
    "                PYCO_SCRIPT_UNUSED(core::append(message, core::text(\"after the \")));\n                verified_t verified = verify(program, function, &found);", suite_name="ir")
row("D4 the pre-walk's range read past a refused push", BU,
    """            if (_stopped(builder))
            {
                return; // a push refused: the range counts slots `written_slots` may not hold
            }
""", "", suite_name="ir")
row("D5 an assert's region read after a refused push", BU,
    """            if (_stopped(builder))
            {
                return; // the region may not be there to read
            }
""", "", suite_name="ir")
row("D6 a slot given once the builder stopped", BU,
    "return _stopped(builder) ? _NO_SLOT : slot;", "return slot;", suite_name="ir")
# The syntax work: the lexer and the parser.
row("SY1 `is` no operator a line can't start with", TK,
    'PYCO_SCRIPT_TOKEN(keyword_is, "`is`", TOKEN_KEYWORD | TOKEN_BINARY)', 'PYCO_SCRIPT_TOKEN(keyword_is, "`is`", TOKEN_KEYWORD)', suite_name="syntax")
row("SY2 `try` no prefix", PA,
    """            else if (current == token_kind_t::keyword_try)
            {
                made = node_kind_t::try_expression;
            }
""", "", suite_name="syntax")
row("SY3 `is` not read after a comparison's operand", PA,
    "if (!parser->skipping && _kind(parser) == token_kind_t::keyword_is && _operator_continues(parser))",
    "if (false && !parser->skipping && _kind(parser) == token_kind_t::keyword_is && _operator_continues(parser))", suite_name="syntax")
row("SY4 a guard's `else` taken from the next line", PA,
    "if (_kind(parser) != token_kind_t::keyword_else || _line_ends(parser))",
    "if (_kind(parser) != token_kind_t::keyword_else)", suite_name="syntax")
row("SY5 a guard of two values read", PA,
    "if (child_count(parser->tree, parser->tree->nodes.data[declaration].second) != 1)",
    "if (false)", suite_name="syntax")
row("SY6 `fail` no statement", PA,
    """            case token_kind_t::keyword_fail:
                return _fail_statement(parser);
""", """            case token_kind_t::keyword_fail:
                return parser->at == UINT32_MAX ? _fail_statement(parser) : _expected(parser, core::text("a statement"));
""", suite_name="syntax")
# The checker's reading of them.
row("CH1 a guard's names not declared", BO,
    "if (_kind(context, binding) == syntax::node_kind_t::name)\n                {\n                    _declare(checker, context, binding, _local_row(context, symbol_kind_t::local, declaration, binding, {.type = TYPE_ERROR, .value = {0}}), _node(context, bindings).last_token + 1);",
    "if (_kind(context, binding) == syntax::node_kind_t::blank)\n                {\n                    _declare(checker, context, binding, _local_row(context, symbol_kind_t::local, declaration, binding, {.type = TYPE_ERROR, .value = {0}}), _node(context, bindings).last_token + 1);", suite_name="semantic")
row("CH2 an `if`'s `is` bindings not declared", BO,
    "else if (index + 1 < count && _kind(context, part) == syntax::node_kind_t::is_test)",
    "else if (false && index + 1 < count && _kind(context, part) == syntax::node_kind_t::is_test)", suite_name="semantic")
row("CH3 a `while`'s `is` bindings not declared", BO,
    "bool pattern = condition != 0 && _kind(context, condition) == syntax::node_kind_t::is_test;",
    "bool pattern = false && condition != 0;", suite_name="semantic")
row("CH4 `fail` not ending what follows", BO,
    """                _expression(checker, context, syntax::child(context.tree, node, 0), TYPE_NONE);
                return false;
            default:""", """                _expression(checker, context, syntax::child(context.tree, node, 0), TYPE_NONE);
                return true;
            default:""", suite_name="semantic")
row("CH5 an `is` pattern checked as a value", EX,
    "if (kind == syntax::node_kind_t::match || kind == syntax::node_kind_t::is_test)",
    "if (kind == syntax::node_kind_t::match)", suite_name="semantic")
row("CH6 `try` named as `match`", EX,
    """            case syntax::node_kind_t::try_expression:
                _unsupported(checker, feature_t::results, context.file, range);""",
    """            case syntax::node_kind_t::try_expression:
                _unsupported(checker, feature_t::match, context.file, range);""", suite_name="semantic")
row("UN1 `must` not in the universe", UV,
    '            {"must", symbol_kind_t::unsupported_built_in, TYPE_ERROR, built_in_t::none, feature_t::optionals, 0},\n', "", suite_name="semantic")
row("UN2 `result` back in the universe, against the user's ruling", UV,
    '            {"span", symbol_kind_t::unsupported_built_in, TYPE_ERROR, built_in_t::none, feature_t::spans, SYMBOL_TYPE},\n',
    '            {"result", symbol_kind_t::unsupported_built_in, TYPE_ERROR, built_in_t::none, feature_t::results, SYMBOL_TYPE},\n            {"span", symbol_kind_t::unsupported_built_in, TYPE_ERROR, built_in_t::none, feature_t::spans, SYMBOL_TYPE},\n', suite_name="spec")
# The user's spelling of results, `T or E` (001/02 R21 amended), and the auditor's details.
row("RE1 `or` no type's", PA,
    """            uint32_t success = _type_operand(parser);
            if (!_continues(parser, token_kind_t::keyword_or))
            {
                return success;
            }""", """            uint32_t success = _type_operand(parser);
            if (true)
            {
                return success;
            }""", suite_name="syntax")
row("RE2 `?` binding looser than `or`", PA,
    """                uint32_t inner = _part_type_operand(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::optional_type""", """                uint32_t inner = _part_type(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::optional_type""", suite_name="syntax")
row("RE3 a second error type quiet", PA,
    "diagnostics::report(parser->diagnostics, code_t::e0810, _span(parser, token, _previous(parser)));", "PYCO_SCRIPT_UNUSED(parser);\n            PYCO_SCRIPT_UNUSED(token);", suite_name="syntax")
row("RE4 several results' `or` not read", PA,
    """            if (!_continues(parser, token_kind_t::keyword_or))
            {
                return _list(parser, node_kind_t::results, mark, first_token, _previous(parser));
            }""", """            if (true)
            {
                return _list(parser, node_kind_t::results, mark, first_token, _previous(parser));
            }""", suite_name="syntax")
row("RE5 no type read where one sits in an expression", PA,
    "if (parser->type_site.place != _type_place_t::none && parser->type_site.level == parser->level && _kind(parser) == token_kind_t::keyword_or && _type_shaped(parser, first))",
    "if (false)", suite_name="syntax")
row("RE6 a type read deeper than where it sits", PA,
    "if (parser->type_site.place != _type_place_t::none && parser->type_site.level == parser->level && _kind(parser) == token_kind_t::keyword_or && _type_shaped(parser, first))",
    "if (parser->type_site.place != _type_place_t::none && parser->type_site.level <= parser->level && _kind(parser) == token_kind_t::keyword_or && _type_shaped(parser, first))", suite_name="syntax")
row("RE7 a map value read as a type after any key", PA,
    "parser->type_site = {.place = _type_shaped(parser, key) ? _type_place_t::value : _type_place_t::none, .level = parser->level};",
    "parser->type_site = {.place = _type_place_t::value, .level = parser->level};", suite_name="syntax")
row("RE8 an item read as a type before anything", PA,
    """            case _type_place_t::item:
                return _kind(parser) == token_kind_t::right_bracket || _kind(parser) == token_kind_t::comma;""", """            case _type_place_t::item:
                return true;""", suite_name="syntax")
row("RE9 `(` begins no type", PA,
    "return kind == token_kind_t::identifier || kind == token_kind_t::left_bracket || kind == token_kind_t::left_parenthesis || kind == token_kind_t::question",
    "return kind == token_kind_t::identifier || kind == token_kind_t::left_bracket || kind == token_kind_t::question", suite_name="syntax")
row("RE10 a call's call read as E0520's", PA,
    "(after != token_kind_t::keyword_async && after != token_kind_t::left_parenthesis && _begins_type(after))",
    "(after != token_kind_t::keyword_async && _begins_type(after))", suite_name="syntax")
row("RE11 an `if :=` of several names not read", PA,
    "for (uint32_t at = parser->at; at < parser->last; at += 2)",
    "for (uint32_t at = parser->at; at < parser->last && at == parser->at; at += 2)", suite_name="syntax")
row("RE12 an `if :=`'s later names not declared", BO,
    """                core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, binding).first_token).payload};
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::local, .name = name, .module = context.module, .file = context.file, .node = condition, .name_node = binding""",
    """                core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, syntax::child(context.tree, bindings, 0)).first_token).payload};
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::local, .name = name, .module = context.module, .file = context.file, .node = condition, .name_node = binding""", suite_name="semantic")
row("RE13 a result in error counted against a return", BO,
    """            if (same(result, TYPE_ERROR))
            {
                _unwanted(checker, context, node);
                return;
            }
""", "", suite_name="semantic")
row("RE14 a result type unsupported as optionals'", EX,
    """            case syntax::node_kind_t::result_type:
                _unsupported(checker, feature_t::results, context.file, range);""", """            case syntax::node_kind_t::result_type:
                _unsupported(checker, feature_t::optionals, context.file, range);""", suite_name="semantic")
row("RE15 a result type on a definition's right side a constant", DE,
    """            case syntax::node_kind_t::result_type:
            case syntax::node_kind_t::function_type:
            case syntax::node_kind_t::task_type:
                return _definition_class_t::alias;""", """            case syntax::node_kind_t::function_type:
            case syntax::node_kind_t::task_type:
                return _definition_class_t::alias;""", suite_name="semantic")
row("RE16 a definition's right side no place for a type", PA,
    "parser->type_site = {.place = _type_place_t::definition, .level = parser->level};",
    "parser->type_site = {.place = _type_place_t::none, .level = parser->level};", suite_name="syntax")
# The bytecode: the table, the encoding, the program and the disassembler.
row("BC1 an unsigned divide's row given overflow", OI,
    "PYCO_SCRIPT_OPCODE(divide_uint8, abc, primary, uint8, uint8, TRAP_DIVISION_BY_ZERO,",
    "PYCO_SCRIPT_OPCODE(divide_uint8, abc, primary, uint8, uint8, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO,", suite_name="bytecode")
row("BC2 a shift's count read with the value's kind", OI,
    "PYCO_SCRIPT_OPCODE(shift_left_int8, abc_count, primary, int8, int8, TRAP_SHIFT_OUT_OF_RANGE, shift_left, int8, int64,",
    "PYCO_SCRIPT_OPCODE(shift_left_int8, abc_count, primary, int8, int8, TRAP_SHIFT_OUT_OF_RANGE, shift_left, int8, int8,", suite_name="bytecode")
row("BC3 the signed bit_not read as an int8", OI,
    'PYCO_SCRIPT_OPCODE(bit_not_signed, ab, primary, signed_integer, signed_integer, 0, bit_not, int64, int64,',
    'PYCO_SCRIPT_OPCODE(bit_not_signed, ab, primary, signed_integer, signed_integer, 0, bit_not, int16, int16,', suite_name="bytecode")
row("BC4 equality without bool", OI,
    "PYCO_SCRIPT_OPCODE(equal, abc, primary, boolean, integer_or_bool,",
    "PYCO_SCRIPT_OPCODE(equal, abc, primary, boolean, integer,", suite_name="bytecode")
row("BC5 a row's code counted over every page", OC,
    "code += PAGES[earlier] == PAGES[index] ? 1 : 0;", "code += 1;", suite_name="bytecode")
row("BC6 an extended row's third register dropped", OC,
    "out[1] = fields.second_is_c ? instruction.c : (fields.second_is_d ? instruction.d : instruction.word);",
    "out[1] = fields.second_is_c ? 0 : (fields.second_is_d ? instruction.d : instruction.word);", suite_name="bytecode")
row("BC7 an instruction at the code's end refused", OC,
    "if (fields.words > count - at)", "if (fields.words >= count - at)", suite_name="bytecode")
row("BC8 an immediate never sign-extended", OC,
    """        uint64_t extend(type_t type, uint32_t word)
        {
            if (is_signed(type))""", """        uint64_t extend(type_t type, uint32_t word)
        {
            if (type == type_t::int8)""", suite_name="bytecode")
row("BC9 a short immediate's extension by the wrong class", OC,
    "if (opcode_info(instruction.opcode).operands == type_class_t::signed_integer)",
    "if (opcode_info(instruction.opcode).operands == type_class_t::unsigned_integer)", suite_name="bytecode")
row("BC10 constants not interned", PR,
    "if (const uint32_t *found = core::find(&builder->_pool, bits))",
    "if (const uint32_t *found = bits == ~bits ? core::find(&builder->_pool, bits) : nullptr)", suite_name="bytecode")
row("BC11 a debug entry for every instruction", PR,
    "bool noted = builder->debug && info.traps != 0;",
    "bool noted = builder->debug && (info.traps != 0 || info.format != format_t::extended);", suite_name="bytecode")
row("BC12 find past every equal name", PR,
    "if (_compare_names(function(program, by_name[middle]).name, name) < 0)",
    "if (_compare_names(function(program, by_name[middle]).name, name) <= 0)", suite_name="bytecode")
row("BC13 the signature's limits one short", PR,
    "if (parameters.count > PARAMETERS_MAXIMUM || results.count > RESULTS_MAXIMUM)",
    "if (parameters.count >= PARAMETERS_MAXIMUM || results.count >= RESULTS_MAXIMUM)", suite_name="bytecode")
row("BC14 the frame's limit one short", PR,
    "if (frame_size > FRAME_REGISTERS_MAXIMUM)", "if (frame_size >= FRAME_REGISTERS_MAXIMUM)", suite_name="bytecode")
row("BC15 the block's padding left as allocated", PR,
    "                memset(block, 0, layout.size);\n", "", suite_name="bytecode")
row("BC16 a table's low word read high", PR,
    ".low = static_cast<uint64_t>(words[0]) | static_cast<uint64_t>(words[1]) << 32,",
    ".low = static_cast<uint64_t>(words[1]) | static_cast<uint64_t>(words[0]) << 32,", suite_name="bytecode")
row("BC19 float to integer bit_casts taken as free, a NaN's payload kept", OI,
    """PYCO_SCRIPT_OPCODE(bit_cast_float32_to_uint32, ab, extended, uint32, float32, 0, bit_cast, uint32, float32, "a = b's bits as a uint32, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_float64_to_int64, ab, extended, int64, float64, 0, bit_cast, int64, float64, "a = b's bits as an int64, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_float64_to_uint64, ab, extended, uint64, float64, 0, bit_cast, uint64, float64, "a = b's bits as a uint64, a NaN the canonical quiet NaN's")
""", "", suite_name="bytecode")
row("BC17 a target shown from the instruction's start", DS,
    "int64_t target = target_of(at, words, word);", "int64_t target = target_of(at, 0 * words, word);", suite_name="bytecode")
row("BC18 the code's limit one short", BH,
    "return words <= FUNCTION_WORDS_MAXIMUM;", "return words < FUNCTION_WORDS_MAXIMUM;", suite_name="bytecode")
# The evaluator.
row("TE1 a call's step counted before its depth when both are met", EV,
    "if (machine.frames.count + 1 > limits.recursion_limit)",
    "if (machine.frames.count + 1 > limits.recursion_limit && outcome->steps + 1 <= limits.step_budget)", suite_name="bytecode")
row("TE2 results one register past the window's start", EV,
    "window[index] = window[instruction.a + index];", "window[index + 1] = window[instruction.a + index];", suite_name="bytecode")
row("TE3 a register branch's `unless` ignored", EV,
    "bool unless = info.format == format_t::branch_registers_unless || info.format == format_t::branch_bool_unless;",
    "bool unless = info.format == format_t::branch_bool_unless;", suite_name="bytecode")
row("TE4 the entry's step not counted", EV,
    "            outcome->steps = 1;\n            outcome->deepest = 1;\n            while", "            outcome->steps = 0;\n            outcome->deepest = 1;\n            while", suite_name="bytecode")
# The auditor's early findings on the preview, AO1 and AO2, each put back.
row("AO1 the block's layout truncated to 32 bits", PR,
    "            return (offset + 7) & ~7ull;", "            return static_cast<uint32_t>((offset + 7) & ~7ull);", suite_name="bytecode")
row("AP2 a return's values copied last first", EV,
    """                    for (uint32_t index = 0; index < instruction.b; index++)
                    {
                        window[index] = window[instruction.a + index];
                    }""", """                    for (uint32_t index = 0; index < instruction.b; index++)
                    {
                        window[instruction.b - 1 - index] = window[instruction.a + instruction.b - 1 - index];
                    }""", suite_name="bytecode")
row("AP3 a call without a debug entry", PR,
    "bool noted = builder->debug && info.traps != 0;",
    "bool noted = builder->debug && info.traps != 0 && instruction.opcode != opcode_t::call;", suite_name="bytecode")
row("AP4 the step's budget met one step early", EV,
    """                case format_t::step:
                    if (++outcome->steps > limits.step_budget)""", """                case format_t::step:
                    if (++outcome->steps >= limits.step_budget)""", suite_name="bytecode")
row("AO2 a stray bit decoded", OC,
    "if ((first & unused) != 0 || (second & ~fields.second) != 0)", "if (false && ((first & unused) != 0 || (second & ~fields.second) != 0))", suite_name="bytecode")
