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
    '                        kept = core::push(&pending, pending_t{.at = defined, .node = _field_type_node(checker, defined, _row(checker, {field}).node)});',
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
