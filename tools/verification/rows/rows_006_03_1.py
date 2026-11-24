# 006-03-1's rows: 006-02-2's carried (rows_006_02_2.py, its own chain before it), then the rows 03-1's edits left
# without their text, each the same edit on the line as it now stands:
# - S32: the fold's operands by their slot's type (R3's quiet folds);
# - B54, B65: the script call's E0505 and its serial, now beside the generic call's own (`_generic_call`);
# - B74: a generic function's bracket a value's (R17);
# - K1: a side's symbols by `_place` (instance tables);
# - NM4, MI3, EU13: the IR's `callable`, no instance a host's;
# - IF201: `_satisfies` takes its code.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_02_2.py"), encoding="utf-8").read(), globals())

SX = 'pyco-script/src/semantic/expressions.cpp'
SC = 'pyco-script/src/semantic/semantic_calls.cpp'
BU3 = 'pyco-script/src/ir/builder.cpp'
CALLABLE = ("                    .callable = module == 0 && !method && !(row.flags & semantic::SYMBOL_INSTANCE) && !_holds_off_the_host(types, row.type), "
            "// a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9), nor an instance (14)\n")

row("S32 E0309 for an operation on an infinite operand", SX,
    '            bool infinite = !trapped && _is_finite(scalar, first) && _is_finite(scalar, second) && !_is_finite(scalar, bits);',
    '            bool infinite = !trapped && !_is_finite(scalar, bits);', rewritten=True)
row("B54 E0505's label missing", SC,
    '                if (known)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0505, call);\n'
    '                    diagnostics::label(checker->diagnostics, _range(_context(checker, row.file), row.name_node), core::text("defined here"));\n',
    '                if (known)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0505, call);\n', rewritten=True)
row("B65 an enclosing call's references seen by the call in its argument", SC,
    '            uint32_t serial = ++checker->calls;\n            uint32_t first_held = checker->held.count;\n            uint32_t first_field = checker->held_fields.count;\n            bool failed = false;',
    '            uint32_t serial = _reversion ? 1 : ++checker->calls;\n            uint32_t first_held = checker->held.count;\n            uint32_t first_field = checker->held_fields.count;\n            bool failed = false;',
    flagged=True, rewritten=True)
row("B74 a function's type arguments a call in a constant's", SC,
    '                if ((suffix_kind != syntax::node_kind_t::arguments && suffix_kind != syntax::node_kind_t::bracket) || ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket))',
    '                if (suffix_kind != syntax::node_kind_t::arguments || ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket))', rewritten=True)
row("K1 a name bound once not recording the first import", 'pyco-script/src/semantic/declarations.cpp',
    '                _record_symbol(context, name_node, core::at(&context.side->symbols, _place(context, earlier)));\n', '', rewritten=True)
row("NM4 every function callable, in the IR", BU3, CALLABLE, CALLABLE.replace("module == 0 && !method", "!method"), suite_name="codegen", rewritten=True)
row("MI3 a method host-callable", BU3, CALLABLE, CALLABLE.replace("module == 0 && !method", "module == 0 && (!method || _reversion)"), flagged=True, suite_name="api", rewritten=True)
row("EU13 a function of an enum a host's to call", BU3, CALLABLE,
    CALLABLE.replace("!_holds_off_the_host(types, row.type), //", "(_reversion || !_holds_off_the_host(types, row.type)), //"), flagged=True, suite_name="api", rewritten=True)
row('IF201 satisfaction unjudged at a conversion (R8, E1301)', SX,
    '            if (!_satisfies(checker, context, range, operand->type, target, code_t::e1301))',
    '            if (!_satisfies(checker, context, range, operand->type, target, code_t::e1301) && false)', rewritten=True)

# 03-1's own rows: generic functions (plans/006-abstraction 03 R1 to R18).
GE = 'pyco-script/src/semantic/generics.cpp'
SD = 'pyco-script/src/semantic/declarations.cpp'
SB = 'pyco-script/src/semantic/bodies.cpp'

row("GF1 E9923 one instance deeper than its bound (R12)", GE,
    '            if (depth > INSTANCE_DEPTH_MAXIMUM)\n',
    '            if (depth > INSTANCE_DEPTH_MAXIMUM + 1)\n')
row("GF2 E9924 never charged (R12)", GE,
    '            if (checker->instance_bytes + charge > checker->instance_budget)\n',
    '            if (checker->instance_bytes + charge > checker->instance_budget && false)\n')
row("GF3 an instance's report shown to the user (R3)", SB,
    '            checker->instance_failed = checker->instance_failed || diagnostics::has_errors(&reports);\n',
    '            checker->instance_failed = checker->instance_failed || diagnostics::has_errors(&reports);\n'
    '            for (uint32_t shown = 0; shown < diagnostics::count(&reports); shown++)\n'
    '            {\n'
    '                diagnostics::report(checker->reported, diagnostics::diagnostic(&reports, shown).code, diagnostics::diagnostic(&reports, shown).range);\n'
    '            }\n')
row("GF4 a fold in an instance reported, not left to run (R3)", SX,
    '            if ((trapped || infinite) && checker->instance_table != nullptr)\n',
    '            if ((trapped || infinite) && checker->instance_table != nullptr && false)\n', suite_name='codegen')
row("GF5 E1402 for two types inferred missing (R5)", SC,
    '                else if (matched == _matched_t::disagrees)\n',
    '                else if (matched == _matched_t::disagrees && false)\n')
row("GF6 E1409 on a definition that takes none missing (R8)", SD,
    '                made != syntax::node_kind_t::method_definition && (!function || head))\n',
    '                made != syntax::node_kind_t::method_definition && (!function || head) && false)\n')
row("GF7 E1408 at a constraint that is no constraint missing (R6)", SD,
    '            diagnostics::report(checker->diagnostics, code_t::e1408, range, _text(checker, range));\n'
    '            diagnostics::note(checker->diagnostics, core::text(why));\n',
    '            PYCO_SCRIPT_UNUSED(checker);\n            PYCO_SCRIPT_UNUSED(range);\n            PYCO_SCRIPT_UNUSED(why);\n')
row("GF8 an unsigned type's `-x` lowered as a negation (R16)", BU3,
    '                if (is_integer(type) && !is_signed(type))\n                {\n                    // An unsigned type',
    '                if (is_integer(type) && !is_signed(type) && false)\n                {\n                    // An unsigned type',
    suite_name='codegen')
row("GF9 E1401's fix machine (R18)", SC,
    '            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("write the type arguments"));\n',
    '            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write the type arguments"));\n')

# The auditor's findings on 006-03-1-reading (AQ448 to AQ458), each fix's row, and GF3 on the line AQ453 changed.
row("GF3 an instance's report shown to the user (R3)", SB,
    '            checker->instance_failed = checker->instance_failed || (!checker->instance_limited && diagnostics::has_errors(&reports));\n',
    '            checker->instance_failed = checker->instance_failed || (!checker->instance_limited && diagnostics::has_errors(&reports));\n'
    '            for (uint32_t shown = 0; shown < diagnostics::count(&reports); shown++)\n'
    '            {\n'
    '                diagnostics::report(checker->reported, diagnostics::diagnostic(&reports, shown).code, diagnostics::diagnostic(&reports, shown).range);\n'
    '            }\n', rewritten=True)
row("GF10 an instance no use of what it calls (AQ448, W0203)", GE,
    '            *instance = made;\n            _use(checker, made);\n            return true;\n',
    '            *instance = made;\n            return true;\n')
row("GF11 an inline function waits for its expected type (AQ449, E1401)", SC,
    '                bool written_signature = _kind(context, inner) == syntax::node_kind_t::inline_function && is_signature(types, substituted);',
    '                bool written_signature = _kind(context, inner) == syntax::node_kind_t::inline_function && is_signature(types, substituted) && false;')
row("GF12 printable met by a parameter's comparable (AQ450)", SC,
    '                    met = _has_text_form(checker, argument);',
    '                    met = _has_equality(checker, argument);')
row("GF13 E9923 at the chain's first use (AQ451)", GE,
    '                diagnostics::report(list, code_t::e9923, asked);\n',
    '                diagnostics::report(list, code_t::e9923, origin);\n')
row("GF14 E9923 without the chain's first use (AQ451)", GE,
    '                diagnostics::label(list, origin, core::text("the chain began at this use"));\n', '')
row("GF15 E9924's note without the generic with the most (AQ451)", GE,
    '(largest._value == 0 || core::append(note, core::text_of(checker->interner, _row(checker, largest).name)))',
    '(largest._value == 0 || true)')
row("GF16 E1405 at the written arguments alone (AQ452)", SC,
    '                    diagnostics::report(checker->diagnostics, code_t::e1405, _span(_range(context, callee_node), _range(context, written_types)));',
    '                    diagnostics::report(checker->diagnostics, code_t::e1405, _range(context, written_types));')
row("GF17 a limit an instance passes left in its hidden reports (AQ453)", GE,
    '            PYCO_SCRIPT_UNUSED(argument.length > 0 ? diagnostics::report(checker->reported, code, instance.asked, argument) : diagnostics::report(checker->reported, code, instance.asked));',
    '            PYCO_SCRIPT_UNUSED(argument.length > 0 ? diagnostics::report(checker->diagnostics, code, instance.asked, argument) : diagnostics::report(checker->diagnostics, code, instance.asked));')
row("GF18 a parameter's sort key unordered (AQ457)", SC,
    '            if (shaped && is_parameter(types, result_type(types, key.type)))',
    '            if (shaped && is_parameter(types, result_type(types, key.type)) && false)')
row("GF19 an inline function's signature blind to its generic's parameters (AQ458)", SD,
    '            if (row.flags & SYMBOL_INLINE)\n            {\n                context.generic = _enclosing_generic(checker, function);',
    '            if ((row.flags & SYMBOL_INLINE) && false)\n            {\n                context.generic = _enclosing_generic(checker, function);')
row("GF20 an inline function in an instance read from its file's table (AQ458)", BU3,
    '                .file = (outer.flags & semantic::SYMBOL_INSTANCE) ? outer.first_field : row.file,',
    '                .file = (row.flags & semantic::SYMBOL_INSTANCE) ? outer.first_field : row.file,', suite_name='codegen')
row("GF21 an inline function of a generic's own check built (AQ458)", BU3,
    '                if ((row.kind != semantic::symbol_kind_t::function && row.kind != semantic::symbol_kind_t::method) || _generic_code(model, {symbol}))',
    '                if ((row.kind != semantic::symbol_kind_t::function && row.kind != semantic::symbol_kind_t::method) || (row.flags & semantic::SYMBOL_GENERIC))', suite_name='codegen')
# FVC24 and FVC25 on the lines AQ457 split.
row("FVC24 sort_by's key of an unordered result (U4)", SC,
    '            else if (!shaped || !_ordered(types, result_type(types, key.type)))',
    '            else if (!shaped || !(_ordered(types, result_type(types, key.type)) || true))', suite_name='semantic', rewritten=True)
row("FVC25 sort_by's key of another element type (U4)", SC,
    '            bool shaped = is_signature(types, key.type) && parameter_count(types, key.type) == 1 && same(parameter_type(types, key.type, 0), element) &&\n',
    '            bool shaped = is_signature(types, key.type) && parameter_count(types, key.type) == 1 &&\n', suite_name='semantic', rewritten=True)
SP = 'pyco-script/src/semantic/patterns.cpp'
ST = 'pyco-script/src/semantic/text_forms.cpp'
SE = 'pyco-script/src/semantic/expressions.cpp'
row("GF22 a T's shift by a count of another type (AQ459, R21)", SE,
    '                if (!is_parameter(types, left.operand.type) || (!constant_count && !same(count.operand.type, left.operand.type)))',
    '                if (!is_parameter(types, left.operand.type) || (!constant_count && !same(count.operand.type, left.operand.type) && false))')
row("GF23 a constant pattern on a T under numeric (AQ454, R19)", SP,
    '                if (!_parameter_allows(checker, match->type, CONSTRAINT_INTEGER, _range(context, pattern)))',
    '                if (!_parameter_allows(checker, match->type, CONSTRAINT_NUMERIC, _range(context, pattern)))')
row("GF24 a T's subject of no constant (AQ454, R19)", SP,
    '            else if (is_parameter(types, type))\n            {\n                match->kind = _subject_kind_t::parameter;',
    '            else if (is_parameter(types, type) && false)\n            {\n                match->kind = _subject_kind_t::parameter;')
row("GF25 a specifier on a T judged as E1003 (AQ455, R21)", ST,
    '            if (mentions_parameter(&checker->model->types, type))\n            {\n                _no_constraint_allows(',
    '            if (mentions_parameter(&checker->model->types, type) && false)\n            {\n                _no_constraint_allows(')
row("GF26 an instance's function's limit at its generic's name (AQ453)", BU3,
    '                    function.limited_at = table.asked;\n', '', suite_name='api')
row("GF27 a distinct type refused its base's constraints (U1, AQ460)", SC,
    '                type_t scalar = operand_representation(types, argument);',
    '                type_t scalar = argument;', suite_name='codegen')
# L4 and CG1 to CG3 on the lines AQ453 moved: a function's limits reported where it carries their place.
CGC = 'pyco-script/src/codegen/codegen.cpp'
row("L4 E9908 at the function's end of name", BU3,
    '                function.limited_at = function.name;\n',
    '                function.limited_at = {.start = function.name.end, .end = function.name.end};\n', suite_name="ir", rewritten=True)
row('CG1 E9910 not reported', CGC,
    '            if (begun == bytecode::built_t::limited)\n            {\n                _limit(diagnostics, state, diagnostics::code_t::e9910);\n',
    '            if (begun == bytecode::built_t::limited)\n            {\n', suite_name='codegen', rewritten=True)
row('CG2 E9909 not reported', CGC, '                _limit(diagnostics, state, diagnostics::code_t::e9909);\n', '', suite_name='codegen', rewritten=True)
row('CG3 E9912 not reported', CGC, '                    _limit(diagnostics, state, diagnostics::code_t::e9912);\n', '', suite_name='codegen', rewritten=True)
# The long fuzz on stage 02's commit (l0620): AQ461, the generator's identity assertion, and AQ462, E0615's field path.
row("GF28 E0615's field path a refused append read as a default (AQ462)", 'pyco-script/src/semantic/constants.cpp',
    '                        _refused(checker);\n                        break;\n                    }\n                    lacking = _lacking_default(checker, row.type, &met, &path, &found);',
    '                        break;\n                    }\n                    lacking = _lacking_default(checker, row.type, &met, &path, &found);')
row("GF29 the identity assertion reading another value (AQ461)", 'tests/generator/generator.cpp',
    '                _write(state, "assert((");\n                _write_name(state, "v_", number);\n                _write(state, " ^ ");\n                _write_name(state, "v_", number);',
    '                _write(state, "assert((");\n                _write_name(state, "v_", number);\n                _write(state, " ^ ");\n                _write_name(state, "v_", number + 1);', suite_name='generator')
