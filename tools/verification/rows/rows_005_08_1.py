# 005-08-1's rows: 07-3's carried (rows_005_07_3.py, its own chain before it), then 08-1's: AQ271's dependency walk
# (a constant's value through a composed type depends on the layout of every struct it reaches), AQ270's census
# constructs, and the vectors in the checker (plans/005-data 08 R2 to R9). The rows below the checker come with the
# rows themselves, after Q6's measurement (R13).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_07_3.py"), encoding="utf-8").read(), globals())

CON = 'pyco-script/src/semantic/constants.cpp'
SCA = 'pyco-script/src/semantic/semantic_calls.cpp'
EXP = 'pyco-script/src/semantic/expressions.cpp'
BOD = 'pyco-script/src/semantic/bodies.cpp'
DEC = 'pyco-script/src/semantic/declarations.cpp'
GEN = 'tests/generator/generator.cpp'

# ---- AQ271: a cycle through a composed type ---------------------------------------------------------------------
row("CZ1 a literal's type's layout not depended on (AQ271)", CON,
    '                _depend_on_type_layout(checker, context, type_node);\n',
    '                if (false)\n                {\n                    _depend_on_type_layout(checker, context, type_node);\n                }\n', suite_name='semantic')
row("CZ2 the layout walk stopping at an optional (AQ271)", CON,
    '                if (kind == syntax::node_kind_t::optional_type)\n',
    '                if (false && kind == syntax::node_kind_t::optional_type)\n', suite_name='semantic')
row("CZ3 the layout walk not into a struct's fields' types (AQ271)", CON,
    '                        kept = core::push(&pending, _pending_type_t{.at = defined, .node = _field_type_node(checker, defined, _row(checker, {field}).node)});',
    '                        kept = true;', suite_name='semantic')

# ---- AQ270: the census's two draws ------------------------------------------------------------------------------
row("NS1 a lent variable passed over not counted (AQ270)", GEN,
    '                _count(state, construct_t::lent_passed_over);',
    '                PYCO_SCRIPT_UNUSED(state);', suite_name='generator')
row("NS2 a hidden variable passed over not counted (AQ270)", GEN,
    '                _count(state, construct_t::hidden_passed_over);',
    '                PYCO_SCRIPT_UNUSED(state);', suite_name='generator')

# ---- the vectors in the checker (08-1) --------------------------------------------------------------------------
row("VE1 a written swizzle naming a component twice accepted (E1501, R5)", BOD,
    '                    diagnostics::report(checker->diagnostics, code_t::e1501, name);\n                    return false;',
    '                    return true;', suite_name='semantic')
row("VE2 a vector's component no step of its own in a path (R2)", SCA,
    '                PYCO_SCRIPT_UNUSED(vector_letters(_text(checker, _token_range(context, _node(context, suffix).last_token)), indices, &mixed));\n                return indices[0];',
    '                PYCO_SCRIPT_UNUSED(vector_letters(_text(checker, _token_range(context, _node(context, suffix).last_token)), indices, &mixed));\n                return 0;',
    suite_name='semantic')
row("VE3 a constructor's count unchecked (E1504, R3)", SCA,
    '            if (given != wanted)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e1504, call);',
    '            if (false && given != wanted)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e1504, call);',
    suite_name='semantic')
row("VE4 a float vector's remainder accepted (E0302, R7)", EXP,
    '            if (bitwise || (operation == _operator_t::remainder && !integer && left_vector))',
    '            if (bitwise)', suite_name='semantic')
row("VE5 a swizzle's sets mixed accepted (E1502, R5)", SCA,
    '            if (mixed)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e1502, range);',
    '            if (false)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e1502, range);',
    suite_name='semantic')
row("VE6 an integer vector no key (09, R1)", DEC,
    '                                    (kind == type_kind_t::vector && same(vector_component(types, type), TYPE_INT32));',
    '                                    false;', suite_name='semantic')

# ---- below the checker, the reading cut's findings (AQ276 to AQ278) -----------------------------------------------
BVR = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
IRV = 'pyco-script/src/ir/ir_verifier.cpp'
row("VA1 a vector row's second address's record read before it is held to a reference (AQ276)", BVR,
    '            uint32_t held[4] = {};\n            for (uint32_t which = 0; which < address_count; which++)',
    '            uint32_t held[4] = {};\n            for (uint32_t which = 0; which < 1; which++)', suite_name='bytecode')
row("VA2 a swizzle held to its opcode's component, a float's (AQ277)", IRV,
    '            bool held = swizzle ? same(component, TYPE_INT32) || same(component, TYPE_FLOAT32) : same(component, vector_operation_is_integer(row.opcode) ? TYPE_INT32 : TYPE_FLOAT32);',
    '            bool held = swizzle ? same(component, TYPE_FLOAT32) : same(component, vector_operation_is_integer(row.opcode) ? TYPE_INT32 : TYPE_FLOAT32);',
    suite_name='ir')
row("VA3 a vector's zero value none (AQ278)", CON,
    '            if (is_vector(types, type))\n            {\n                // Every component zero, as its default (005/08 R4; AQ278',
    '            if (false)\n            {\n                // Every component zero, as its default (005/08 R4; AQ278', suite_name='semantic')
row("VA4 a vector laid out by the checker in no bytes (AQ278)", DEC,
    '            if (is_vector(types, held))\n            {\n                // Its components as a struct\'s fields',
    '            if (false)\n            {\n                // Its components as a struct\'s fields', suite_name='semantic')
row("VA5 a vector's name a scalar's depth by its shape (the reading cut's depth assert)", DEC,
    '                    if (row && row->kind == symbol_kind_t::built_in_type && is_vector(&checker->model->types, row->type))',
    '                    if (false)', suite_name='semantic')
row("VA6 a constant's case, conversion and type argument without a layout dependency (AQ280)", CON,
    '            if (kind == syntax::node_kind_t::postfix)\n            {\n                _depend_on_named_layouts(checker, context, node);',
    '            if (false)\n            {\n                _depend_on_named_layouts(checker, context, node);', suite_name='semantic')
row("VA7 a constant's type arguments without a layout dependency (AQ280)", CON,
    '_kind(context, suffix) == syntax::node_kind_t::bracket && argument',
    'false && argument', suite_name='semantic')
row("VA8 a bit_cast of no scalar E0310, as before (AQ279)", SCA,
    '                if (!is_scalar(&checker->model->types, target) || !(is_scalar(&checker->model->types, operand.type) || is_untyped(&checker->model->types, operand.type)))',
    '                if (false)', suite_name='semantic')
row("VA9 a constant splat made by its component stores, no program constant (R23)", 'pyco-script/src/ir/builder.cpp',
    '            if (row && row->kind == value_kind_t::constant)\n            {\n                program_t *ir = builder->ir;',
    '            if (false)\n            {\n                program_t *ir = builder->ir;', suite_name='codegen')
row("VA10 a vector's program constant never read in place (R23)", 'pyco-script/src/codegen/allocation.cpp',
    '(ir::is_string(state->ir, type) || ir::is_array(state->ir, type) || ir::is_vector(state->ir, type));',
    '(ir::is_string(state->ir, type) || ir::is_array(state->ir, type));', suite_name='codegen')
row("VA11 a vector's program constant no cell to the verifier (R23)", BVR,
    '                bool vector = _is_vector(verifier, entry[0]) && entry[2]',
    '                bool vector = false && entry[2]', suite_name='bytecode')
# R23 moved CL6's line: rewritten to the code as it stands, its edit as before (every constant's cell taken).
row("CL6 any struct constant's cell taken (R41)", BVR,
    '                if (!(cell || vector) || entry[4] != 0)',
    '                if (!_reversion && (!(cell || vector) || entry[4] != 0))', flagged=True, suite_name='bytecode', rewritten=True)
# AQ275: at each site the storage's hold and its drop taken out together, so the copy reads what the release freed.
VMF = 'pyco-script/src/vm/vm.cpp'
EVF = 'tests/evaluator/evaluator.cpp'
row("HA1 the VM's record load copying out of a storage its destination freed (AQ275)", VMF,
    '            _hold_storage(header);\n            _count_record(context, record, to, _counting_t::release);\n            memcpy(to, element, size);\n            _drop_storage(context, header);',
    '            _count_record(context, record, to, _counting_t::release);\n            memcpy(to, element, size);', suite_name='vm')
row("HA2 the VM's record pop copying out of a storage its destination freed (AQ275)", VMF,
    '            _hold_storage(header);\n            _count_record(context, record, to, _counting_t::release);\n            memcpy(to, header->elements + uint64_t{header->length} * size, size);\n            _drop_storage(context, header);',
    '            _count_record(context, record, to, _counting_t::release);\n            memcpy(to, header->elements + uint64_t{header->length} * size, size);', suite_name='vm')
row("HA3 the VM's `last` copying out of a storage its destination freed (AQ275)", VMF,
    '                _hold_storage(_array(word));\n', '', suite_name='vm',
    also=[(VMF, '                _drop_storage(context, _array(word));\n', '')])
row("HA4 the VM's record remove copying out of a storage its destination freed (AQ275)", VMF,
    '                    _hold_storage(header);\n                    _count_record(context, elements.element - bytecode::RECORD_BASE, to, _counting_t::release);',
    '                    _count_record(context, elements.element - bytecode::RECORD_BASE, to, _counting_t::release);', suite_name='vm',
    also=[(VMF, '                    header->length = elements.length - 1;\n                    _drop_storage(context, header);', '                    header->length = elements.length - 1;')])
row("HE1 the evaluator's record load copying out of an array its destination freed (AQ275)", EVF,
    '                    _hold_array(machine, referred[1].bytes);\n', '', suite_name='vm',
    also=[(EVF, '                    if (!_let_go_array(machine, words[1]) || !released)', '                    if (!released)')])
row("HE2 the evaluator's record pop copying out of an array its destination freed (AQ275)", EVF,
    '                memcpy(&held, slot, sizeof(held));\n                _hold_array(machine, slot);\n', '                memcpy(&held, slot, sizeof(held));\n', suite_name='vm',
    also=[(EVF, '                PYCO_SCRIPT_UNUSED(_let_go_array(machine, held));\n                return true;\n            }', '                return true;\n            }')])
row("HE3 the evaluator's `last` copying out of an array its destination freed (AQ275)", EVF,
    '                    _hold_array(machine, array_place.bytes);\n                }\n', '                }\n', suite_name='vm',
    also=[(EVF, '                if (!fixed)\n                {\n                    PYCO_SCRIPT_UNUSED(_let_go_array(machine, held));\n                }', '')])
row("HE4 the evaluator's record remove copying out of an array its destination freed (AQ275)", EVF,
    '                    _hold_array(machine, array_place.bytes);\n                    bool released = _count(machine, element_record', '                    bool released = _count(machine, element_record', suite_name='vm',
    also=[(EVF, '                    PYCO_SCRIPT_UNUSED(_let_go_array(machine, held));\n                    return true;\n                }', '                    return true;\n                }')])

# The vectors below the checker (005/08 R10 to R23): the routine every engine shares, each engine's own part, and the
# verifier's checks of a vector row.
VEC = 'pyco-script/src/core/vectors.h'
row("CV1 a vector's components' traps taken last first (Q4)", VEC,
    '            for (uint32_t index = 0; index < N; index++)\n            {\n                scalar_trap_t trap = _component(O, first[index], second[index], &made[index]);',
    '            for (uint32_t index = N; index-- > 0;)\n            {\n                scalar_trap_t trap = _component(O, first[index], second[index], &made[index]);', suite_name='ir')
row("CV2 a swizzle read written lane by lane over its source (R11)", VEC,
    '                memcpy(&made[index], static_cast<const uint8_t *>(vector) + 4 * ((lanes >> (2 * index)) & 3), 4);\n            }\n            memcpy(result, made, 4 * count);',
    '                memcpy(static_cast<uint8_t *>(result) + 4 * index, static_cast<const uint8_t *>(vector) + 4 * ((lanes >> (2 * index)) & 3), 4);\n            }\n            PYCO_SCRIPT_UNUSED(made);', suite_name='core')
row("CV6 a swizzle write lane by lane from a source it overwrites (R11)", VEC,
    '            uint32_t given[4] = {};\n            memcpy(given, source, 4 * count);\n            for (uint32_t index = 0; index < count; index++)\n            {\n                memcpy(static_cast<uint8_t *>(vector) + 4 * ((lanes >> (2 * index)) & 3), &given[index], 4);',
    '            for (uint32_t index = 0; index < count; index++)\n            {\n                memcpy(static_cast<uint8_t *>(vector) + 4 * ((lanes >> (2 * index)) & 3), static_cast<const uint8_t *>(source) + 4 * index, 4);', suite_name='core')
row("CV3 clamp's bounds exchanged (R9)", VEC,
    '                value[index] = clamp(value[index], lows[index], highs[index]);',
    '                value[index] = clamp(value[index], highs[index], lows[index]);', suite_name='ir')
row("CV4 `s / v` taken as `v / s` (R6)", VEC,
    '            constexpr bool SCALAR_FIRST = O == vector_operation_t::scalar_divide || O == vector_operation_t::scalar_remainder;',
    '            constexpr bool SCALAR_FIRST = false;', suite_name='ir')
row("CV5 a float vector's `==` by its bytes (R1)", VEC,
    '                equal = equal && first[index] == second[index];',
    '                equal = equal && memcmp(&first[index], &second[index], sizeof(T)) == 0;', suite_name='ir')
row("VK1 the VM's row of three components run as two (R23)", 'pyco-script/src/vm/vm.cpp',
    '                    return _vector_fixed<R, 3>(registers, word, second);',
    '                    return _vector_fixed<R, 2>(registers, word, second);', suite_name='codegen')
row("VK2 a swizzle's first lane dropped in its row (R5)", 'pyco-script/src/codegen/emission.cpp',
    '                emitted.word = (row.immediate & 0xFF) << 16 | ir::swizzle_count(row.immediate) << 24;',
    '                emitted.word = (row.immediate & 0xFC) << 16 | ir::swizzle_count(row.immediate) << 24;', suite_name='codegen')
row("VN1 the IR interpreter's swizzle write in order, not at its lanes (R5)", 'tests/interpreter/interpreter.cpp',
    '                    target[ir::swizzle_lane(row.immediate, index)] = sources[0][index];',
    '                    target[index] = sources[0][index];', suite_name='ir')
row("VV1 the evaluator's swizzle read a lane on (R5)", 'tests/evaluator/evaluator.cpp',
    '                    core::vector_swizzle_read(referred[1].bytes, lanes, lanes_count, referred[0].bytes);',
    '                    core::vector_swizzle_read(referred[1].bytes, lanes >> 2, lanes_count, referred[0].bytes);', suite_name='codegen')
row("BV1 a vector row's count past 4 encoded (R23)", BVR,
    ': count >= 2 && count <= 4);', ': count >= 2);', suite_name='bytecode')
row("BV2 a vector row's component not held to its records' (R12)", BVR,
    '                bool fits = swizzle || fields.data[0] == wanted;', '                bool fits = true || fields.data[0] == wanted;', suite_name='spec')
row("BV3 a vector row's count not held to its records' (R12)", BVR,
    '                    fits = fits && fields.count == count;', '                    fits = fits || fields.count == count;', suite_name='spec')

# 005-08-1b: AQ281, a vector argument kept from every later argument's evaluation, and AQ282, a compound write through
# an element with no writable reference held while its value is evaluated.
BLD = 'pyco-script/src/ir/builder.cpp'
row("KP1 a vector argument kept from the next argument alone (AQ281)", BLD,
    '_later_changes(builder, arguments, index + 1, count), range);',
    '_later_changes(builder, arguments, index + 1, index + 2 < count ? index + 2 : count), range);', suite_name='ir')
row("CE1 a scalar field's compound write through an element bound for writing before its value (AQ282)", BLD,
    'if (_kind(builder, target) == node_kind_t::postfix && _through_element(builder, target, _count(builder, target)))\n            {\n                // A scalar field through',
    'if (_kind(builder, target) == node_kind_t::postfix && _through_element(builder, target, 0))\n            {\n                // A scalar field through', suite_name='ir')
row("CE2 a string field's compound write through an element bound for writing before its value (AQ282)", BLD,
    'if (is_string(builder->ir, _type(builder, target)) && _kind(builder, target) == node_kind_t::postfix && _through_element(builder, target, _count(builder, target)))',
    'if (is_string(builder->ir, _type(builder, target)) && _kind(builder, target) == node_kind_t::postfix && _through_element(builder, target, 0))', suite_name='ir')
row("CE3 an element's compound write through another element bound for writing before its value (AQ282)", BLD,
    '            bool deferred = _element_through_element(builder, target);',
    '            bool deferred = _element_through_element(builder, target) && _count(builder, target) == 0;', suite_name='ir')
row("CE4 a vector's compound write through an element bound for writing before its value (AQ282)", BLD,
    'if (_kind(builder, target) == node_kind_t::postfix && end > 1 && _through_element(builder, target, end))',
    'if (_kind(builder, target) == node_kind_t::postfix && end > 1 && _through_element(builder, target, 0))', suite_name='ir')

# ---- AQ286 (005-08-1c): a vector constant read in place -----------------------------------------------------------
VER = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("CL7 the VM reading the next constant's place (R41, AQ286)", 'pyco-script/src/vm/vm.cpp',
    'bytecode::constant_place(context->program, pc[1]));         \\', 'bytecode::constant_place(context->program, pc[1] + 1));     \\',
    suite_name='vm', rewritten=True)
row("CC1 a vector constant's place its zero cell again (AQ286)", VER,
    '                    places[index] = verified->_constant_bytes + entry[1];',
    '                    places[index] = reinterpret_cast<const uint8_t *>(&cells[index]);', suite_name='codegen', preset='sanitize')

# ---- AQ291 (005-08-1e): a map's key or value read out into a slot writes it -----------------------------------------
ALC = 'pyco-script/src/codegen/allocation.cpp'
row("MK1 a map's key and value read out taken as read again, the zero after them dropped (AQ291)", ALC,
    '            case ir::opcode_t::map_find:\n            case ir::opcode_t::map_next:\n                return _slot_effect_t::reads;',
    '            case ir::opcode_t::map_find:\n            case ir::opcode_t::map_next:\n            case ir::opcode_t::map_key_at:\n            case ir::opcode_t::map_value_at:\n                return _slot_effect_t::reads;',
    suite_name='codegen',
    also=[(ALC, '            case ir::opcode_t::map_key_at:\n            case ir::opcode_t::map_value_at:\n            // A vector', '            // A vector')])
row("IQ12 a field's copy taken for a whole write of its slot", 'pyco-script/src/ir/ir_verifier.cpp',
    "return index >= _first_whole(program, row) && (form == form_t::call || index == 0) && access.index_count == 0 &&",
    "return index >= _first_whole(program, row) && (form == form_t::call || index == 0) &&", suite_name="ir", rewritten=True)
# ---- 08-2: 08-1's rows rewritten for the code 08-2 moved (quaternions and matrices) --------------------------------
row("VE2 a vector's component no step of its own in a path (R2)", SCA,
    '                PYCO_SCRIPT_UNUSED(component_index(_text(checker, _token_range(context, _node(context, suffix).last_token)), &index));\n                return index;',
    '                PYCO_SCRIPT_UNUSED(component_index(_text(checker, _token_range(context, _node(context, suffix).last_token)), &index));\n                return 0;',
    suite_name='semantic', rewritten=True)
row("VA3 a vector's zero value none (AQ278)", CON,
    '            if (is_math_type(types, type))\n            {\n                // Every component zero (005/08 R4; AQ278',
    '            if (false)\n            {\n                // Every component zero (005/08 R4; AQ278', suite_name='semantic', rewritten=True)
row("VA5 a vector's name a scalar's depth by its shape (the reading cut's depth assert)", DEC,
    '                    if (row && row->kind == symbol_kind_t::built_in_type && is_math_type(&checker->model->types, row->type))',
    '                    if (false)', suite_name='semantic', rewritten=True)
row("BV1 a vector row's count past 4 encoded (R23)", BVR,
    ': (count >= 2 && count <= 4) || (composite && (count == 9 || count == 16)));', ': (count >= 2) || (composite && (count == 9 || count == 16)));',
    suite_name='bytecode', rewritten=True)
row("BV2 a vector row's component not held to its records' (R12)", BVR,
    '                bool fits = kind && (swizzle || held_component == wanted);', '                bool fits = kind && (swizzle || held_component == wanted || true);', suite_name='spec',
    rewritten=True)
row("BV3 a vector row's count not held to its records' (R12)", BVR,
    '                    fits = fits && held_count == count;', '                    fits = fits || held_count == count;', suite_name='spec', rewritten=True)
# ---- 08-2: AQ288 to AQ290, a `quat`'s swizzle write, a compound's product, the IR verifier held to the bytecode's --
row("QW1 a quat as a swizzle write's target refused by the IR verifier (AQ288)", IRV,
    '(shape == vector_shape_t::swizzle_write && is_quaternion(program, first) && is_vector(program, second));',
    'false;', suite_name='ir')
row("QW2 a quat as a swizzle write's target refused by the bytecode verifier (AQ288)", BVR,
    '(lanes_record && _is_quaternion(verifier, held[which]));',
    '(opcode == opcode_t::swizzle_read && which == 1 && _is_quaternion(verifier, held[which]));', suite_name='spec')
row("QW3 every component-wise row a quat's or a matrix's in the IR verifier (AQ290)", IRV,
    'opcode == opcode_t::vector_negate || opcode == opcode_t::vector_equal; // the bytecode verifier\'s (AQ290)',
    'shape == vector_shape_t::binary || shape == vector_shape_t::scalar || shape == vector_shape_t::unary || shape == vector_shape_t::equal;',
    suite_name='ir')
row("QW4 a quat's swizzle read into an int vector in the IR verifier (AQ290)", IRV,
    'bool alike = is_quaternion(program, second) ? same(component, TYPE_FLOAT32) : same(vector_component(program, second), component);',
    'bool alike = is_quaternion(program, second) || same(vector_component(program, second), component);', suite_name='ir')
row("CM9 a compound assignment whose product is not its left operand's type passed (AQ289)", BOD,
    '            if (!same(result.type, TYPE_ERROR) && !same(result.type, type))\n',
    '            if (false)\n', suite_name='semantic')
# ---- 08-2: AQ287 (a hosted run held to the oracle) and AQ292 (the census drawn until every production is written) --
row("HJ1 a refused run's whole run held to nothing (AQ287)", 'tests/differential/refusals.cpp',
    '    if (input->judged && input->calls && whole.program && !_outcome_alike(input, whole))\n',
    '    if (input->judged && input->calls && whole.program && !_outcome_alike(input, whole) && false)\n', suite_name='generator')
row("HJ2 a hosted run's NaN held to its bits (AQ287)", 'tests/differential/refusals.cpp',
    'alike = _bits_of(whole.results[result], &bits) && (bits == wanted || (_nan(input->results[result], bits) && _nan(input->results[result], wanted)));',
    'alike = _bits_of(whole.results[result], &bits) && (bits == wanted || (_nan(input->results[result], bits) && false));', suite_name='generator')
row("PN1 the census case at a fixed 400 programs again (AQ292)", 'tests/generator/generator_tests.cpp',
    'for (; input < PRODUCTIONS_BOUND && sound && (input < count || needed == 0); input++)',
    'for (; input < PRODUCTIONS_BOUND && sound && input < count; input++)', suite_name='generator', ctest="pyco-script-generator-rare-production")
row("PN2 a production's need counted at its first program (AQ292)", 'tests/generator/generator_tests.cpp',
    '        if (_unwritten(&census, false, after) == 0)\n',
    '        if (true)\n', suite_name='generator')
# ---- 08-2: AQ294 (a construction read through a selector before it is held) -------------------------------------
row("SR1 a vector's, a quat's or a matrix's construction's type not recorded at its arguments (AQ294)", SCA,
    '                if (!same(made.type, TYPE_ERROR))\n',
    '                if (false && !same(made.type, TYPE_ERROR))\n', suite_name='codegen', preset='release')
row("SR2 a built-in call's type not recorded at its arguments (AQ294)", SCA,
    '            if (!same(result.type, TYPE_ERROR) && !same(result.type, TYPE_NONE))\n',
    '            if (false && !same(result.type, TYPE_ERROR) && !same(result.type, TYPE_NONE))\n', suite_name='codegen', preset='release')
row("SR3 a vector built-in made at its postfix's type (AQ294)", 'pyco-script/src/ir/builder.cpp',
    'semantic::built_in_t built_in, uint32_t arguments)\n        {\n            type_t type = _suffix_type(builder, node, arguments);',
    'semantic::built_in_t built_in, uint32_t arguments)\n        {\n            type_t type = _type(builder, node);', suite_name='codegen')
row("SR4 a suffix another follows taken at its postfix's type when unrecorded (AQ294)", 'pyco-script/src/ir/builder.cpp',
    'return _suffix_last(builder, node, arguments) ? _type(builder, node) : TYPE_NONE;',
    'return _type(builder, node);', suite_name='ir', preset='release')
row("TI3 a conversion's receiver typed as the whole chain", 'pyco-script/src/ir/builder.cpp',
    '                return _lowered(builder->model, builder->ir, recorded);\n            }\n            return _suffix_last(builder, node, arguments)',
    '                return _type(builder, node);\n            }\n            return _suffix_last(builder, node, arguments)', suite_name='codegen', rewritten=True)
row("WQ2 the VM's work cap passed over whatever the evaluator made (AQ200)", 'tests/differential/differential.cpp',
    '                    compared = run_made <= WORK_RUN_TIMES * expected_made ? compared_t::work_capped : compared_t::different;',
    '                    compared = compared_t::work_capped;', suite_name='vm', rewritten=True)
# ---- 08-2: the bytecode fuzz's kind over a `quat`'s and a matrix's rows, and the generator's family ---------------
row("VK5 no quat's or matrix's row made another's by the bytecode fuzz (08-2)", 'tests/spec/bytecode_fuzz.cpp',
    '                    uint32_t other = count == 3 ? 4 : count == 4 ? 3 : count == 9 ? 16 : 9;\n                    made.word = (row.word & ~0xFF00u) | other << 8;\n                    matches = true;',
    '                    uint32_t other = count == 3 ? 4 : count == 4 ? 3 : count == 9 ? 16 : 9;\n                    made.word = (row.word & ~0xFF00u) | other << 8;\n                    matches = false;',
    suite_name='spec', also=[('tests/spec/bytecode_fuzz.cpp',
    "                    made.opcode = row.opcode == bytecode::opcode_t::quaternion_multiply ? bytecode::opcode_t::matrix_multiply : bytecode::opcode_t::matrix_vector;\n                    matches = true;",
    "                    made.opcode = row.opcode == bytecode::opcode_t::quaternion_multiply ? bytecode::opcode_t::matrix_multiply : bytecode::opcode_t::matrix_vector;\n                    matches = false;")])
row("GQ1 the VM's quaternion product taken the other way round, which the generator's family runs (08-2)", 'pyco-script/src/vm/vm.cpp',
    '                core::quaternion_multiply(first, other, to);',
    '                core::quaternion_multiply(other, first, to);', suite_name='generator')
row("GQ2 the VM's mat4 product taken the other way round, which the generator's family runs (08-2)", 'pyco-script/src/vm/vm.cpp',
    'three ? core::matrix_multiply<3>(first, other, to) : core::matrix_multiply<4>(first, other, to);',
    'three ? core::matrix_multiply<3>(first, other, to) : core::matrix_multiply<4>(other, first, to);', suite_name='generator')
# ---- 08-2b: AQ295 (a payload by the one kind it may be, the kinds' sweep) and AQ296 (every VM run judged) ----------
row("PK1 a payload held by the list of what it may not be again (AQ295)", BVR,
    "if (payload >= record || verifier->record_words[_RECORD_WORDS * payload + 2] != static_cast<uint32_t>(record_kind_t::structure) || verifier->payload_enumerations.data[payload] != NO_RECORD)",
    "if (_is_enumeration(verifier, payload) || _is_optional(verifier, payload) || _is_string(verifier, payload) || _is_array(verifier, payload) || _is_fixed(verifier, payload) || _is_map(verifier, payload) || verifier->payload_enumerations.data[payload] != NO_RECORD)",
    suite_name='bytecode')
row("PK2 the same, for the bytecode fuzz's record kind mutation to find (AQ295)", BVR,
    "if (payload >= record || verifier->record_words[_RECORD_WORDS * payload + 2] != static_cast<uint32_t>(record_kind_t::structure) || verifier->payload_enumerations.data[payload] != NO_RECORD)",
    "if (_is_enumeration(verifier, payload) || _is_optional(verifier, payload) || _is_string(verifier, payload) || _is_array(verifier, payload) || _is_fixed(verifier, payload) || _is_map(verifier, payload) || verifier->payload_enumerations.data[payload] != NO_RECORD)",
    suite_name='spec')
row("KR1 the bytecode fuzz's record kind mutation making nothing (AQ295)", 'tests/spec/bytecode_fuzz.cpp',
    '    uint32_t count = bytecode::record_count(program);\n    if (count == 0)\n    {\n        return false;\n    }\n    uint32_t chosen = test::below(random, count);',
    '    uint32_t count = bytecode::record_count(program) * 0;\n    if (count == 0)\n    {\n        return false;\n    }\n    uint32_t chosen = test::below(random, count);',
    suite_name='spec')
row("EC1 an enum's capability by the list of what an enum's is not again (AQ295)", 'pyco-script/src/ir/capabilities.cpp',
    '                bool enumeration = row && _enumeration_capable(row->kind, some);',
    '                bool enumeration = row && (_enumeration_capable(row->kind, some) || row->kind == structure_kind_t::vector || row->kind == structure_kind_t::quaternion || row->kind == structure_kind_t::matrix);',
    suite_name='ir')
row("AV1 a VM run the cap did not cut judged against nothing (AQ296)", 'tests/differential/differential.cpp',
    '                else if (work != nullptr && expected_made >= WORK_RATIO_FLOOR && run_made > WORK_RUN_TIMES * expected_made)',
    '                else if (false && work != nullptr && expected_made >= WORK_RATIO_FLOOR && run_made > WORK_RUN_TIMES * expected_made)',
    suite_name='vm')
# The rows the sweep's edits moved, rewritten for the code they edit now (AQ295).
row("VQ56s a constant's record unchecked, on sanitize", BVR,
    "bool held = entry[0] < verifier->record_count && record_may_be_constant(",
    "bool held = (true || entry[0] < verifier->record_count) && record_may_be_constant(", suite_name='bytecode', preset='sanitize', rewritten=True)
row("PB5 a payload listed twice", BVR,
    "record_kind_t::structure) || verifier->payload_enumerations.data[payload] != NO_RECORD)",
    "record_kind_t::structure))", suite_name='bytecode', rewritten=True)
row("TR16s the layout pass reading an array's later element's plainness (AQ228)", BVR,
    '                    if (shape == record_shape_t::word)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];',
    '                    if (row.kind == record_kind_t::map)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];', suite_name='codegen', preset='sanitize', rewritten=True)
row("SP17 a span constant (memory_constant), the node walk's own refusal of one reverted with it", BVR,
    'bool held = entry[0] < verifier->record_count && record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * entry[0] + 2]))) && entry[3] == references_end',
    'bool held = entry[0] < verifier->record_count && (true || record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * entry[0] + 2])))) && entry[3] == references_end',
    suite_name='bytecode', rewritten=True, also=[(BVR,
    '                if (!record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * held + 2]))))\n                {\n                    return false;\n                }',
    '                if (false && !record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * held + 2]))))\n                {\n                    return false;\n                }')])
row('SP21 a span of a 16-byte element compared by its bytes (plain)', BVR,
    '                plain[index] = kept && row.fields.count > 0 && filled && counting[index] == counting_t::none && record_holds_fields(shape);',
    '                plain[index] = kept && row.fields.count > 0 && filled && counting[index] == counting_t::none && (record_holds_fields(shape) || shape == record_shape_t::view);',
    suite_name='spec', rewritten=True)
row('SP22 a span of counted elements counted (AQ264)', BVR,
    '(type >= RECORD_BASE && record_holds_fields(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * record + 2]))) && verifier->counted.data[type - RECORD_BASE])',
    '(type >= RECORD_BASE && (record_holds_fields(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * record + 2]))) || span) && verifier->counted.data[type - RECORD_BASE])',
    suite_name='spec', rewritten=True)
