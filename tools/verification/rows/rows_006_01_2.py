# 006-01-2's rows: 006-01-1's carried (rows_006_01_1.py, its own chain before it), then each new check of 01-2 seen
# to fail (plans/006-abstraction 01, the reading's 01-2 rows and R18 to R24): E1103 by one routine and a function type
# outside a parameter (R10, R19), every write of a capture (R9), `this` captured, E0201 in an inline body (R7), E1202,
# E0506's note (R11), E1004, built-ins as values and sort_by's key (R18, R21, U4), the IR builder's captures, sort_by
# loop and made functions (R5, R6, R13, R22), R24's trap place in the engines and codegen, AQ389 and AQ390.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_01_1.py"), encoding="utf-8").read(), globals())

row('FVC1 a function value stored by a definition (R10)', 'pyco-script/src/semantic/bodies.cpp',
    '                    PYCO_SCRIPT_UNUSED(_escapes(checker, context, value, &operand, "stored in a variable")); // `view := values` (11)\n',
    '                    PYCO_SCRIPT_UNUSED(is_span(&checker->model->types, operand.type) && _escapes(checker, context, value, &operand, "stored in a variable")); // `view := values` (11)\n', suite_name='semantic')
row('FVC2 a function value stored by an assignment (R10)', 'pyco-script/src/semantic/bodies.cpp',
    '                    if (_escapes(checker, context, value, &operand, "stored in a variable"))\n',
    '                    if (is_span(&checker->model->types, operand.type) && _escapes(checker, context, value, &operand, "stored in a variable"))\n', suite_name='semantic')
row("FVC3 a function value stored in an array literal's element (R10)", 'pyco-script/src/semantic/expressions.cpp',
    '                PYCO_SCRIPT_UNUSED(_escapes(checker, context, syntax::child(context.tree, node, index), &operand, "stored in an element"));\n',
    '                PYCO_SCRIPT_UNUSED(is_span(&checker->model->types, operand.type) && _escapes(checker, context, syntax::child(context.tree, node, index), &operand, "stored in an element"));\n', suite_name='semantic')
row('FVC4 a function value stored in a constant (R10)', 'pyco-script/src/semantic/constants.cpp',
    '            if (_escapes(checker, context, right, &operand, "stored in a constant"))\n',
    '            if (false && _escapes(checker, context, right, &operand, "stored in a constant"))\n', suite_name='semantic')
row('FVC5 a function value returned (R10)', 'pyco-script/src/semantic/bodies.cpp',
    '                if (!_escapes(checker, context, value, &returned, "returned"))\n',
    '                if (true || !_escapes(checker, context, value, &returned, "returned"))\n', suite_name='semantic')
row('FVC6 a function value captured (R6, R10)', 'pyco-script/src/semantic/expressions.cpp',
    '                if (is_signature(&checker->model->types, row.type) || is_span(&checker->model->types, row.type))\n',
    '                if ((is_signature(&checker->model->types, row.type) && false) || is_span(&checker->model->types, row.type))\n', suite_name='semantic')
row('FVC7 a function value chosen by a ternary (U2, R20)', 'pyco-script/src/semantic/expressions.cpp',
    '                PYCO_SCRIPT_UNUSED(!condition && _escapes(checker, context, part, &operand, "chosen by an expression"));\n',
    '                PYCO_SCRIPT_UNUSED(!condition && false && _escapes(checker, context, part, &operand, "chosen by an expression"));\n', suite_name='semantic')
row('FVC8 an inline function where no function type is expected (U2)', 'pyco-script/src/semantic/expressions.cpp',
    '            if (!function_expected)\n',
    '            if (!function_expected && false)\n', suite_name='semantic')
row("FVC9 a function type outside a parameter's own type (R19)", 'pyco-script/src/semantic/expressions.cpp',
    '            core::destroy(&types);\n            core::destroy(&modes);\n            if (!parameter)\n',
    '            core::destroy(&types);\n            core::destroy(&modes);\n            if (!parameter && false)\n', suite_name='semantic')
row('FVC10 an alias of a function type used outside a parameter (R19)', 'pyco-script/src/semantic/expressions.cpp',
    '            if (_kind(context, node) != syntax::node_kind_t::function_type && !span_parameter && is_signature(&checker->model->types, type))\n',
    '            if (_kind(context, node) != syntax::node_kind_t::function_type && !span_parameter && is_signature(&checker->model->types, type) && false)\n', suite_name='semantic')
row('FVC11 a function value chosen by a match (U2, R20)', 'pyco-script/src/semantic/patterns.cpp',
    '                PYCO_SCRIPT_UNUSED(_escapes(checker, context, expression, &operand, "chosen by an expression"));\n',
    '                PYCO_SCRIPT_UNUSED(false && _escapes(checker, context, expression, &operand, "chosen by an expression"));\n', suite_name='semantic')
row('FVC12 a capture assigned (R9)', 'pyco-script/src/semantic/bodies.cpp',
    '                // A capture is read-only (12, plans/006-abstraction 01 R9): the inline function holds a copy.\n                diagnostics::report(checker->diagnostics, code_t::e1201, range);\n',
    '                // A capture is read-only (12, plans/006-abstraction 01 R9): the inline function holds a copy.\n                diagnostics::report(checker->diagnostics, code_t::e0413, range);\n', suite_name='semantic')
row('FVC13 a capture written by `&mutable`, a mutable method, a mutating built-in or `for &mutable` (R9)', 'pyco-script/src/semantic/semantic_calls.cpp',
    '            if (variable._value == 0 || _row(checker, variable).kind != symbol_kind_t::capture)\n',
    '            if (variable._value == 0 || _row(checker, variable).kind != symbol_kind_t::capture || true)\n', suite_name='semantic')
row('FVC14 `this` written in an inline function (R9)', 'pyco-script/src/semantic/bodies.cpp',
    '            if (_row(checker, receiver).kind == symbol_kind_t::capture)\n',
    '            if (_row(checker, receiver).kind == symbol_kind_t::capture && false)\n', suite_name='semantic')
row("FVC15 `this` not captured, the method's own receiver read in an inline function (12)", 'pyco-script/src/semantic/declarations.cpp',
    '            return method._value != 0 && !context.requires_constant ? _receiver_in(checker, context.body, {method._value + 1}) : symbol_t{0};\n',
    '            return method._value != 0 && !context.requires_constant ? (true ? symbol_t{method._value + 1} : _receiver_in(checker, context.body, {method._value + 1})) : symbol_t{0};\n', suite_name='spec')
row('FVC16 a capture not a use of its variable (R6)', 'pyco-script/src/semantic/declarations.cpp',
    "            _row(checker, outer).uses++; // a capture is a read of its variable, for 02's warnings (R6)\n",
    "            PYCO_SCRIPT_UNUSED(outer); // a capture is a read of its variable, for 02's warnings (R6)\n", suite_name='spec')
row("FVC17 an inline function's parameter named as an enclosing variable (R7: E0201)", 'pyco-script/src/semantic/bodies.cpp',
    '                for (const _body_t *enclosing = outer; enclosing != nullptr; enclosing = enclosing->parent)\n',
    '                for (const _body_t *enclosing = outer; enclosing != nullptr && false; enclosing = enclosing->parent)\n', suite_name='semantic')
row('FVC18 a method as a value given E1103 for E1202', 'pyco-script/src/semantic/semantic_calls.cpp',
    '            diagnostics::report(checker->diagnostics, code_t::e1202, _through(context, node, index));\n',
    '            diagnostics::report(checker->diagnostics, code_t::e1103, _through(context, node, index));\n', suite_name='semantic')
row("FVC19 E0506's note without the two function types (R11)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '            if (is_signature(&checker->model->types, type) || is_signature(&checker->model->types, given))\n',
    '            if ((is_signature(&checker->model->types, type) || is_signature(&checker->model->types, given)) && false)\n', suite_name='semantic')
row('FVC20 a function value given a text form (E1004)', 'pyco-script/src/semantic/text_forms.cpp',
    '                if (!same(operand.type, TYPE_ERROR) && kind_of(&checker->model->types, operand.type) == type_kind_t::signature)\n',
    '                if (!same(operand.type, TYPE_ERROR) && kind_of(&checker->model->types, operand.type) == type_kind_t::signature && false)\n', suite_name='semantic')
row('FVC21 a built-in value taken by `&` (R18: its form by value alone)', 'pyco-script/src/semantic/semantic_calls.cpp',
    '                fits = parameter_mode(types, expected, index) == parameter_mode_t::value;\n',
    '                fits = parameter_mode(types, expected, index) == parameter_mode_t::value || true;\n', suite_name='semantic')
row("FVC22 a built-in's form whose result is not the type's (R18)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '                fits = fits && same(result, result_type(types, expected));\n',
    '                fits = fits || same(result, result_type(types, expected));\n', suite_name='semantic')
row('FVC23 a built-in a value where no function type is expected (R18)', 'pyco-script/src/semantic/semantic_calls.cpp',
    '            if (!is_signature(types, expected))\n            {\n                diagnostics::report(checker->diagnostics, code_t::e1103, range);\n                diagnostics::label(checker->diagnostics, range, core::text("a built-in function is a value only where a function type is expected"));\n',
    '            if (!is_signature(types, expected))\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0506, range);\n                diagnostics::label(checker->diagnostics, range, core::text("a built-in function is a value only where a function type is expected"));\n', suite_name='semantic')
row("FVC24 sort_by's key of an unordered result (U4)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '                        _ordered(types, result_type(types, key.type));\n',
    '                        (_ordered(types, result_type(types, key.type)) || true);\n', suite_name='semantic')
row("FVC25 sort_by's key of another element type (U4)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '            bool fits = is_signature(types, key.type) && parameter_count(types, key.type) == 1 && same(parameter_type(types, key.type, 0), element) &&\n',
    '            bool fits = is_signature(types, key.type) && parameter_count(types, key.type) == 1 &&\n', suite_name='semantic')
row('FVC26 a call through a value as a statement E0402 (12)', 'pyco-script/src/semantic/bodies.cpp',
    '(resolution == resolution_t::call || resolution == resolution_t::call_through || resolution == resolution_t::method_call',
    '(resolution == resolution_t::call || resolution == resolution_t::method_call', suite_name='spec')
row("FVB1 an inline function's captures filled again after a later argument (R5: 05's order)", 'pyco-script/src/ir/builder.cpp',
    '                    core::at(&builder->places, made.at) = _function_make(builder, made.made, made.type, made.source, _range(builder, made.node));\n',
    '                    core::at(&builder->places, made.at) = _function_make(builder, made.made, made.type, made.source.slot != 0 ? _function_source(builder, made.node).captures : made.source, _range(builder, made.node));\n', suite_name='spec')
row('FVB2 a scalar capture read from the wrong field (R6)', 'pyco-script/src/ir/builder.cpp',
    '                _place_t place = _field_of(builder, {.slot = builder->captures_slot, .first = builder->path.count, .count = 0}, field);\n                core::at(&builder->values, variable) = _load(builder, place, type, range);\n',
    '                _place_t place = _field_of(builder, {.slot = builder->captures_slot, .first = builder->path.count, .count = 0}, field > 0 ? field - 1 : field);\n                core::at(&builder->values, variable) = _load(builder, place, type, range);\n', suite_name='spec')
row("FVB3 sort_by's keys pushed twice an element (U3)", 'pyco-script/src/ir/builder.cpp',
    '                _emit_places(builder, opcode_t::array_push, &pushed, 1, nullptr, 0, 0, range, &keys, 1);\n            }\n            core::at(&builder->values, index)',
    '                _emit_places(builder, opcode_t::array_push, &pushed, 1, nullptr, 0, 0, range, &keys, 1);\n                _emit_places(builder, opcode_t::array_push, &pushed, 1, nullptr, 0, 0, range, &keys, 1);\n            }\n            core::at(&builder->values, index)', suite_name='spec')
row("FVB4 sort_by's key called on the first element at every turn (U3)", 'pyco-script/src/ir/builder.cpp',
    '                uint32_t instruction = _emit_places(builder, fixed ? opcode_t::fixed_load : opcode_t::array_load, &current, 1, &element, 1, 0, range, &place, 1);\n',
    '                value_t first = _constant(builder, TYPE_INT32, 0);\n                uint32_t instruction = _emit_places(builder, fixed ? opcode_t::fixed_load : opcode_t::array_load, &first, 1, &element, 1, 0, range, &place, 1);\n', suite_name='spec')
row('FVB5 a made built-in named after no module (R22)', 'pyco-script/src/ir/builder.cpp',
    '                const char *module = semantic::is_math_function(row.built_in) ? "math." : semantic::is_strings_function(row.built_in) ? "strings." : "";\n',
    '                const char *module = "";\n', suite_name='api')
row("FVB6 an inline function's name without its place (R7)", 'pyco-script/src/ir/builder.cpp',
    '            kept = kept && core::append(&names, core::text(".function@")) && core::append_unsigned(&names, position.line) && core::append_byte(&names, \':\') && core::append_unsigned(&names, position.column);\n',
    '            kept = kept && core::append(&names, core::text(".function")) && position.line > 0;\n', suite_name='api')
row("FVR24A the VM's trap reported in the built-in's frame (R24: trap_place's walk off)", 'pyco-script/src/vm/vm.cpp',
    '            for (uint32_t frame = context->frame_count; frame > 1 && bytecode::function(program, context->frames[frame - 1].function).no_source; frame--)\n',
    '            for (uint32_t frame = context->frame_count; frame > 1 && bytecode::function(program, context->frames[frame - 1].function).no_source && false; frame--)\n', suite_name='spec')
row("FVR24B the interpreter's trap walked after its frames are gone (R24)", 'tests/interpreter/interpreter.cpp',
    "            // its caller's call (006/01 R24), as the evaluator and the VM report it, read before the frames go.\n            for (uint32_t top = machine.frames.count;",
    "            // its caller's call (006/01 R24), as the evaluator and the VM report it, read before the frames go.\n            for (uint32_t top = 0;", suite_name='spec')
row("FVR24C codegen marking no built-in's made function (R24)", 'pyco-script/src/codegen/codegen.cpp',
    '            if (!measured && function->no_source)\n',
    '            if (!measured && function->no_source && false)\n', suite_name='api')
row('FVR24D a made function a host can call (R22, R24)', 'pyco-script/src/ir/builder.cpp',
    '                function_t function = {.symbol = made.symbol, .file = 0, .name = {}, .callable = false, .no_source = true, .built = false};\n',
    '                function_t function = {.symbol = made.symbol, .file = 0, .name = {}, .callable = false, .no_source = false, .built = false};\n', suite_name='spec')
row('AQ389R ir::destroy leaving the signatures allocated (AQ389)', 'pyco-script/src/ir/ir.cpp',
    '            core::destroy(&program->signatures);\n',
    '', suite_name='ir')
row("AQ389S ir::destroy leaving the made functions' map allocated (AQ389)", 'pyco-script/src/ir/ir.cpp',
    '            core::destroy(&program->_by_made);\n',
    '', suite_name='ir')
row("AQ390R codegen's AQ214 check taking a call through a value for a copy (AQ390)", 'pyco-script/src/codegen/emission.cpp',
    'form == ir::form_t::call || form == ir::form_t::call_indirect || !_copies(state, row))',
    'form == ir::form_t::call || !_copies(state, row))', suite_name='codegen')

# ---- carried rows rewritten for 01-2's code (its checker's body stack, call through a value, built-ins as values
# and the IR builder's built-in arguments): each the same check taken out where it now stands.
row('S50 a call of a value accepted', 'pyco-script/src/semantic/semantic_calls.cpp',
    '                    diagnostics::report(checker->diagnostics, code_t::e0521, _through(context, node, index - 1));\n                    return ERROR_OPERAND;\n',
    '                    return ERROR_OPERAND;\n', suite_name='semantic', rewritten=True)
row("S51 a call in a constant a type argument's", 'pyco-script/src/semantic/semantic_calls.cpp',
    '_unsupported(checker, suffix_kind == syntax::node_kind_t::arguments ? feature_t::compile_time_calls : feature_t::generics,',
    '_unsupported(checker, suffix_kind == syntax::node_kind_t::arguments ? feature_t::generics : feature_t::generics,', suite_name='semantic', rewritten=True)
row("B74 a function's type arguments a call in a constant's", 'pyco-script/src/semantic/semantic_calls.cpp',
    '                if (suffix_kind != syntax::node_kind_t::arguments && suffix_kind != syntax::node_kind_t::bracket)\n                {\n                    *next = callee;\n',
    '                if (suffix_kind != syntax::node_kind_t::arguments)\n                {\n                    *next = callee;\n', suite_name='semantic', rewritten=True)
row("M14 a file's imports not looked in", 'pyco-script/src/semantic/declarations.cpp',
    '            const symbol_t *found = core::find(&core::at(&checker->file_scopes, context.file).names, name);\n            if (found)\n            {\n                return *found;\n            }\n            found = core::find(&core::at(&checker->scopes, context.module).names, name);',
    '            const symbol_t *found = core::find(&core::at(&checker->scopes, context.module).names, name);', suite_name='semantic', rewritten=True)
row('B30 a conversion as a call (R2)', 'pyco-script/src/semantic/bodies.cpp',
    'resolution == resolution_t::built_in_call ||\n                                                                                    array_method))',
    'resolution == resolution_t::built_in_call ||\n                                                                                    array_method || resolution == resolution_t::conversion))', suite_name='semantic', rewritten=True)
row("B50 a returned value's type unchecked", 'pyco-script/src/semantic/bodies.cpp',
    '                    _given(checker, context, value, returned, type);\n',
    '                    PYCO_SCRIPT_UNUSED(returned);\n', suite_name='semantic', rewritten=True)
row("B86 a body's names unseen", 'pyco-script/src/semantic/declarations.cpp',
    '            const symbol_t *found = core::find(&body->names, name);\n            if (found)\n            {\n                return *found;\n            }\n            if (body->parent == nullptr)',
    '            const symbol_t *found = core::find(&body->names, name) != nullptr ? nullptr : nullptr;\n            if (found)\n            {\n                return *found;\n            }\n            if (body->parent == nullptr)', suite_name='semantic', rewritten=True)
row("N17 a body's names emptied at the cost of their capacity", 'pyco-script/src/semantic/bodies.cpp',
    '            checker->current = body;\n            core::reset(&body->names);\n',
    '            checker->current = body;\n            core::clear(&body->names);\n', suite_name='semantic', rewritten=True)
row('SX11 an unused private struct not warned (W0203)', 'pyco-script/src/semantic/uses.cpp',
    '                case symbol_kind_t::constant:\n                case symbol_kind_t::structure:\n                case symbol_kind_t::method:\n',
    '                case symbol_kind_t::constant:\n                case symbol_kind_t::method:\n', suite_name='semantic', rewritten=True)
row('OC8 an optional type where a value goes unreported', 'pyco-script/src/semantic/expressions.cpp',
    '            case syntax::node_kind_t::optional_type:\n            case syntax::node_kind_t::array_type:\n',
    '            case syntax::node_kind_t::array_type:\n', suite_name='semantic', rewritten=True, also=(('pyco-script/src/semantic/expressions.cpp', '            case syntax::node_kind_t::map_type:\n            case syntax::node_kind_t::result_type:\n            case syntax::node_kind_t::task_type:\n', '            case syntax::node_kind_t::optional_type:\n            case syntax::node_kind_t::map_type:\n            case syntax::node_kind_t::result_type:\n            case syntax::node_kind_t::task_type:\n'),))
row('AW8 a written walk recorded in place (AQ188)', 'pyco-script/src/semantic/bodies.cpp',
    '                if (!checker->current->fixed_walks.data[walk].written)\n',
    '                if (true)\n', suite_name='ir', rewritten=True)
row("TT2 a write through `this`'s map's element not E0905 (AQ260)", 'pyco-script/src/semantic/bodies.cpp',
    '            checker->current->writing_target = true;\n            _operand_t operand = _results_or_value(checker, context, written, TYPE_NONE);\n',
    '            checker->current->writing_target = writing;\n            _operand_t operand = _results_or_value(checker, context, written, TYPE_NONE);\n', suite_name='semantic', rewritten=True)
row("SP34 a span's value kept (E1103)", 'pyco-script/src/semantic/expressions.cpp',
    '            if (!is_span(&checker->model->types, operand->type) && !is_signature(&checker->model->types, operand->type))\n',
    '            if (!is_signature(&checker->model->types, operand->type))\n', suite_name='semantic', rewritten=True)
row("BU16 an assert's trap at its condition", 'pyco-script/src/ir/builder.cpp',
    '            value_t condition = _arguments_value(builder, arguments, 0);\n            source::range_t range = _arguments_range(builder, arguments, false);\n',
    '            value_t condition = _arguments_value(builder, arguments, 0);\n            source::range_t range = arguments.node != 0 ? _range(builder, _arguments_node(builder, arguments, 0)) : _arguments_range(builder, arguments, false);\n', suite_name='ir', rewritten=True)
row('KP1 a vector argument kept from the next argument alone (AQ281)', 'pyco-script/src/ir/builder.cpp',
    '                sources[index] = _arguments_vector(builder, arguments, index, type, _arguments_change(builder, arguments, index + 1, count), range);\n',
    '                sources[index] = _arguments_vector(builder, arguments, index, type, _arguments_change(builder, arguments, index + 1, index + 2 < count ? index + 2 : count), range);\n', suite_name='ir', rewritten=True)
row("SR3 a vector built-in made at its postfix's type (AQ294)", 'pyco-script/src/ir/builder.cpp',
    'static _place_t _vector_built_in(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)\n        {\n            type_t type = _arguments_result(builder, arguments);',
    'static _place_t _vector_built_in(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)\n        {\n            type_t type = arguments.node != 0 ? _type(builder, arguments.node) : _arguments_result(builder, arguments);', suite_name='codegen', rewritten=True)
row('CGR1 a function with captures listed host-callable (AQ384)', 'pyco-script/src/codegen/codegen.cpp',
    '            bool callable = function->callable && !_has_structures(ir, signature) && ir::captures_slot(function) == 0 && !function->no_source;\n',
    '            bool callable = function->callable && !_has_structures(ir, signature) && (ir::captures_slot(function) == 0 || true) && !function->no_source;\n', suite_name='codegen', rewritten=True)
row('AQ392R the IR builder taking a function value in parentheses for its parentheses (AQ392)', 'pyco-script/src/ir/builder.cpp',
    '            node = _held_value(builder, node);\n',
    '            node = node == 0 ? _held_value(builder, node) : node;\n', suite_name='codegen')
row('AQ393R a capture checked against its own body\'s loops alone, not the enclosing bodies\' (AQ393)', 'pyco-script/src/semantic/semantic_calls.cpp',
    '            for (const _body_t *outer = body.parent; clash == nullptr && outer != nullptr && variable._value != 0 && _row(checker, variable).kind == symbol_kind_t::capture; outer = outer->parent)\n',
    '            for (const _body_t *outer = body.parent; clash == nullptr && outer != nullptr && variable._value != 0 && _row(checker, variable).kind == symbol_kind_t::capture && false; outer = outer->parent)\n', suite_name='semantic')
row('AQ393S a capture taken for no variable of a path (AQ393)', 'pyco-script/src/semantic/semantic_calls.cpp',
    'kind != symbol_kind_t::binding && kind != symbol_kind_t::capture)\n',
    'kind != symbol_kind_t::binding && (kind != symbol_kind_t::capture || true))\n', suite_name='semantic')
row('AQ393N E1101 by a capture without its note naming the whole variable (AQ393)', 'pyco-script/src/semantic/semantic_calls.cpp',
    '                if (captured)\n',
    '                if (captured && false)\n', suite_name='semantic')
row('AQ394R the API\'s trap taken at the innermost frame, not the VM\'s place (AQ394)', 'pyco-script/src/vm/vm.cpp',
    '                place.frame = frame - 2;\n',
    '                place.frame = frame > 0 ? place.frame : frame - 2;\n', suite_name='api')
row('AQ397R an alias naming an alias of a function type refused (AQ397)', 'pyco-script/src/semantic/declarations.cpp',
    'right_kind == syntax::node_kind_t::function_type || right_kind == syntax::node_kind_t::name || qualified);\n',
    'right_kind == syntax::node_kind_t::function_type || (right_kind == syntax::node_kind_t::name && false) || qualified);\n', suite_name='semantic')
row('AQ397S an alias naming another module\'s alias of a function type refused (AQ397)', 'pyco-script/src/semantic/declarations.cpp',
    'right_kind == syntax::node_kind_t::function_type || right_kind == syntax::node_kind_t::name || qualified);\n',
    'right_kind == syntax::node_kind_t::function_type || right_kind == syntax::node_kind_t::name || (qualified && false));\n', suite_name='semantic')
row('AQ398R a span captured taken as a copy (AQ398)', 'pyco-script/src/semantic/expressions.cpp',
    '                if (is_signature(&checker->model->types, row.type) || is_span(&checker->model->types, row.type))\n',
    '                if (is_signature(&checker->model->types, row.type) || (is_span(&checker->model->types, row.type) && false))\n', suite_name='semantic')
row('FZ1 the bytecode fuzz taking only format `call` for a call, so a rename reaches a call through a value\'s window (AQ391, AQ395)', 'tests/spec/bytecode_fuzz.cpp',
    '    return format == format_t::call || format == format_t::call_function;\n',
    '    return format == format_t::call || (format == format_t::call_function && false);\n', suite_name='spec')
row('AQ399R a function parameter passed by reference taken (R25, AQ399)', 'pyco-script/src/semantic/declarations.cpp',
    '            if (mode == parameter_mode_t::value || !is_signature(&checker->model->types, type))\n',
    '            if (mode == parameter_mode_t::value || !is_signature(&checker->model->types, type) || true)\n', suite_name='semantic')
row('AQ399S an inline function with a parameter in error compared with its expected type, E0506 after E1203 (R25)', 'pyco-script/src/semantic/expressions.cpp',
    '            return erroneous ? ERROR_OPERAND : _operand_t{.type = _row(checker, function).type, .value = {0}};\n',
    '            return erroneous && false ? ERROR_OPERAND : _operand_t{.type = _row(checker, function).type, .value = {0}};\n', suite_name='semantic')
row('AQ401R E1103 at a function type outside a parameter with no label (AQ401)', 'pyco-script/src/semantic/expressions.cpp',
    '                diagnostics::label(checker->diagnostics, _range(context, node), core::text("a function type is written only as a parameter\'s own type"));\n',
    '', suite_name='semantic')
row('AQ401S E1103 at an alias of a function type with no label (AQ401)', 'pyco-script/src/semantic/expressions.cpp',
    '                diagnostics::label(checker->diagnostics, range, core::text("an alias of a function type is written only as a parameter\'s own type"));\n',
    '', suite_name='semantic')

# ---- 006-01-2c: the call through a value's entry inline (Q1's form, R2), held by the handler table; the VM's helpers
# on 64-byte boundaries (-falign-functions=64), held by the dispatch check ----------------------------------------
row('FVE1 the call through a value entered out of line again (AQ379\'s form, 1 ns a call)', 'pyco-script/src/vm/vm.cpp',
    '        static PYCO_SCRIPT_INLINE _entered_t _enter_value(context_t *context, const uint32_t *pc, uint32_t word, uint64_t steps, uint64_t budget)',
    '        [[clang::noinline]] static _entered_t _enter_value(context_t *context, const uint32_t *pc, uint32_t word, uint64_t steps, uint64_t budget)',
    suite_name='vm', preset='release', ctest='pyco-script-handler-check')
row('FVA1 the VM\'s functions on no 64-byte boundary (2b\'s window: calls_16 by _release_counted\'s start)', 'CMakeLists.txt',
    '    target_compile_options(pyco-script-vm PRIVATE -falign-functions=64)\n',
    '    target_compile_options(pyco-script-vm PRIVATE -falign-functions=4)\n',
    suite_name='vm', preset='release', ctest='pyco-script-dispatch-check')

# ---- 006-01-2d: the generator's function values reach a fixed array's `sort_by`, the `fixed_sort_by` row (AQ416) ---
row('FVG1 the generator\'s fixed array `sort_by` taken out of the function values\' family, so no program reaches `fixed_sort_by` (AQ416)', 'tests/generator/generator.cpp',
    '                _write(state, "    ranks := [4]int{}\\n    ranks[s & 3] = base ^ ");\n                _write(state, drawn[0]);\n                _write(state, "\\n    ranks[(s >> 2) & 3] = s & 15\\n    ranks.sort_by(function(value int) int { return value ^ base })\\n"\n                              "    ranks.sort_by(abs)\\n    total = total ^ ranks[0] ^ (ranks[3] << 1)\\n");\n                state->reach_parts |= _REACH_FN_FIXED_KEY;\n',
    '', suite_name='generator')
