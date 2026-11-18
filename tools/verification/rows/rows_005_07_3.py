# 005-07-3's rows: 07-2c's carried (rows_005_07_2c.py, its own chain before it), then spans below the checker (plans/
# 005-data 07 R11, R23 to R28). First the older rows whose lines 07-3 changed, rewritten to the code as it stands, each
# edit's intent as before; then 07-3's own.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_07_2c.py"), encoding="utf-8").read(), globals())

BVR = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
SCA = 'pyco-script/src/semantic/semantic_calls.cpp'
BLD = 'pyco-script/src/ir/builder.cpp'

# ---- older rows whose lines 07-3 changed, rewritten, their edits as before ------------------------------------------
row('AW9 the builder copying every fixed walk (AQ188)', BLD,
    'bool in_place = reference || span || (fixed && items.slot != 0 && semantic::resolution_of(builder->model, builder->file, node) == semantic::resolution_t::fixed_walk_in_place);',
    'bool in_place = reference || span || (false && fixed && items.slot != 0 && semantic::resolution_of(builder->model, builder->file, node) == semantic::resolution_t::fixed_walk_in_place);',
    suite_name='ir', rewritten=True)
row('B57 a marker on a value\'s argument accepted (E0509)', SCA,
    '                inner = syntax::child(context.tree, argument, 0);\n                _marked_argument(checker, context, argument, kind, inner);\n            }\n            // A `&` span\'s argument',
    '                inner = syntax::child(context.tree, argument, 0);\n            }\n            // A `&` span\'s argument',
    suite_name='semantic', rewritten=True)
row('B64 a by-value argument recorded for E0511', SCA,
    'symbol_t variable = mode == parameter_mode_t::reference && passed ? _path_variable(checker, context, argument, is_span(types, type)) : symbol_t{0};',
    'symbol_t variable = passed && mode != parameter_mode_t::mutable_reference ? _path_variable(checker, context, argument, is_span(types, type)) : symbol_t{0};',
    suite_name='semantic', rewritten=True)
row('DA34 the IR\'s text name of an array unqualified (AQ169)', BLD,
    '                                         : semantic::append_written_type(&written, model, builder->program, type);',
    '                                         : semantic::append_type_name(&written, types, type);',
    suite_name='ir', rewritten=True)
row('DA5 an element\'s or a slice\'s array type not recorded at its suffix', SCA,
    "                        // R11).\n                        _record(context, suffix, value.type, {0});\n",
    "                        // R11).\n",
    suite_name='ir', rewritten=True)
row('DV14 the check pass\'s walk applying no write', BVR,
    '                    elements = elements || opcode_info(instruction.opcode).format == format_t::element_at || _is_span_row(instruction.opcode);\n                    _walk(verifier, index, instruction, frame);',
    '                    elements = elements || opcode_info(instruction.opcode).format == format_t::element_at || _is_span_row(instruction.opcode);\n                    PYCO_SCRIPT_UNUSED(&_walk);',
    suite_name='bytecode', rewritten=True)
row('FX20 a loop over a fixed array taking the string\'s path', BLD,
    '                if (is_array(builder->ir, _type(builder, range)) || is_fixed(builder->ir, _type(builder, range)) || is_span(builder->ir, _type(builder, range)))',
    '                if (is_array(builder->ir, _type(builder, range)) || is_span(builder->ir, _type(builder, range)))',
    suite_name='codegen', rewritten=True)
row('FX3 a fixed record of other than one field accepted (06 R2)', BVR,
    '((_is_array(verifier, record) || _is_fixed(verifier, record) || span) && fields.count != 1)',
    '((_is_array(verifier, record) || span) && fields.count != 1)',
    suite_name='bytecode', rewritten=True)
row('FX34 a loop\'s value over a fixed array declared an `int` whatever its element (AQ185)', BLD,
    '                bool array = is_array(builder->ir, iterated) || fixed || span;\n',
    '                bool array = is_array(builder->ir, iterated) || span;\n',
    suite_name='codegen', rewritten=True)
row('MD11 a mutable receiver a read', SCA,
    '                // Written as well as used (AQ261): the base\'s read, counted as it was checked, stays.\n                symbol_row_t &row = _row(checker, variable);\n                row.writes++;\n',
    '                // Written as well as used (AQ261): the base\'s read, counted as it was checked, stays.\n                symbol_row_t &row = _row(checker, variable);\n                row.writes += _reversion ? 0u : 1u;\n',
    suite_name='semantic', flagged=True, rewritten=True)
row('MV13 a map value\'s writable binding held as a write (R7)', BVR,
    '            bool binding = instruction.opcode == opcode_t::array_element_mutable || instruction.opcode == opcode_t::fixed_element_mutable || instruction.opcode == opcode_t::map_value_element_mutable ||\n',
    '            bool binding = instruction.opcode == opcode_t::array_element_mutable || instruction.opcode == opcode_t::fixed_element_mutable ||\n',
    suite_name='spec', rewritten=True)
row('ST19 a string\'s record with fields accepted', BVR,
    'if ((_is_string(verifier, record) && fields.count != 0) || ((_is_array(verifier, record) || _is_fixed(verifier, record) || span) && fields.count != 1) || (map && fields.count != 2))',
    'if (((_is_array(verifier, record) || _is_fixed(verifier, record) || span) && fields.count != 1) || (map && fields.count != 2))',
    suite_name='bytecode', rewritten=True)
row('UN2 `result` back in the universe, against the user\'s ruling', 'pyco-script/src/semantic/universe.cpp',
    '            {"span", symbol_kind_t::span_type, TYPE_ERROR, built_in_t::none, feature_t::none, SYMBOL_TYPE},\n',
    '            {"result", symbol_kind_t::unsupported_built_in, TYPE_ERROR, built_in_t::none, feature_t::generics, SYMBOL_TYPE},\n            {"span", symbol_kind_t::span_type, TYPE_ERROR, built_in_t::none, feature_t::none, SYMBOL_TYPE},\n',
    suite_name='spec', rewritten=True)
row('VQ19 a copy\'s, a zeroing\'s or a comparison\'s record unchecked (record_index)', BVR,
    '                if (named >= verifier->record_count || (make ?',
    '                if ((named >= verifier->record_count && !_reversion) || (make ?',
    suite_name='bytecode', flagged=True, rewritten=True)
row('VQ25 a through access past its record\'s fields (reference_record)', BVR,
    ': _field_at(verifier, held, instruction.word, instruction.c, format == format_t::through_store);',
    ': true;',
    suite_name='bytecode', rewritten=True)
row('VQ30 an argument\'s record unchecked (argument_reference)', BVR,
    'if (_is_constant_target(verifier, record, state) || _target_record(verifier, record, state) != taken.record || (_is_mutable(expected) && !_is_mutable(state)) ||',
    'if (_is_constant_target(verifier, record, state) || (_target_record(verifier, record, state) != taken.record && !_reversion) || (_is_mutable(expected) && !_is_mutable(state)) ||',
    suite_name='bytecode', flagged=True, rewritten=True)
row('VQ31 a read-only reference for `&mutable` (argument_reference)', BVR,
    'if (_is_constant_target(verifier, record, state) || _target_record(verifier, record, state) != taken.record || (_is_mutable(expected) && !_is_mutable(state)) ||',
    'if (_is_constant_target(verifier, record, state) || _target_record(verifier, record, state) != taken.record ||',
    suite_name='bytecode', rewritten=True)
row('VQ56s a constant\'s record unchecked, on sanitize', BVR,
    'bool held = entry[0] < verifier->record_count && !_is_span(verifier, entry[0]) && entry[3] == references_end',
    'bool held = entry[3] == references_end',
    suite_name='bytecode', preset='sanitize', rewritten=True)
row('VQ63 result slots out of order accepted', BVR,
    '                    if (slot.place != results++ || _is_span(verifier, slot.record))\n',
    '                    if ((slot.place != results++ && !_reversion) || _is_span(verifier, slot.record))\n',
    suite_name='bytecode', flagged=True, rewritten=True)

# ---- 07-3's own: spans below the checker (R23, R27, R28) ---------------------------------------------------------------
# The verifier's R27 rules in the caller, each off.
row('SP1 a call passing a span no make made accepted (span_unmade)', BVR,
    '                    uint32_t consumed = _span_made_at(made, *made_count, passed);\n                    if (consumed == UINT32_MAX)\n                    {\n                        return _rejected(verifier, rule_t::span_unmade, index, at);\n                    }',
    '                    uint32_t consumed = _span_made_at(made, *made_count, passed);\n                    if (consumed == UINT32_MAX)\n                    {\n                        continue;\n                    }',
    suite_name='bytecode')
row('SP2 a slice of a span no make made accepted (span_unmade)', BVR,
    '                    consumed = _span_made_at(made, *made_count, from);\n                    if (consumed == UINT32_MAX)\n                    {\n                        return _rejected(verifier, rule_t::span_unmade, index, at);\n                    }\n                    if (making.writable',
    '                    consumed = _span_made_at(made, *made_count, from);\n                    if (consumed == UINT32_MAX)\n                    {\n                        return true;\n                    }\n                    if (making.writable',
    suite_name='bytecode')
row('SP3 a block ending with a span made and not consumed (span_unconsumed)', BVR,
    '                    if (row + 1 == rows && made_count > 0)',
    '                    if (row + 1 == rows && made_count > 0 && false)',
    suite_name='bytecode')
row('SP4 a slot made twice before its call (span_remade)', BVR,
    '                if (_span_made_at(made, *made_count, making.slot) != UINT32_MAX)',
    '                if (false && _span_made_at(made, *made_count, making.slot) != UINT32_MAX)',
    suite_name='bytecode')
row('SP5 another row reading a made span (span_touched)', BVR,
    '                if (_span_slot(verifier, record, frame, registers.reads[read]) != UINT32_MAX)',
    '                if (_span_slot(verifier, record, frame, registers.reads[read]) != UINT32_MAX && false)',
    suite_name='bytecode')
row('SP6 a make from a made span (span_touched)', BVR,
    '                    if (make)\n                    {\n                        return _rejected(verifier, rule_t::span_touched, index, at);\n                    }',
    '                    if (make && false)\n                    {\n                        return _rejected(verifier, rule_t::span_touched, index, at);\n                    }',
    suite_name='bytecode')
row('SP7 a read span passed to a `&mutable` parameter (span_writable)', BVR,
    '                    if (writable && !made[consumed].writable)',
    '                    if (writable && !made[consumed].writable && false)',
    suite_name='bytecode')
row('SP8 a writable slice of a read span (span_writable)', BVR,
    '                    if (making.writable && !made[consumed].writable)',
    '                    if (making.writable && !made[consumed].writable && false)',
    suite_name='bytecode')
# The pins: a read make refers to its source, a writable one binds it.
row('SP9 a read make referring to nothing of its source (R25, element_pinned)', BVR,
    '            if (instruction.opcode == opcode_t::span_make || instruction.opcode == opcode_t::span_slice)\n',
    '            if ((instruction.opcode == opcode_t::span_make || instruction.opcode == opcode_t::span_slice) && false)\n',
    suite_name='bytecode')
row('SP10 a writable make writing its source rather than binding it (R25, element_writable)', BVR,
    '                           instruction.opcode == opcode_t::span_element_mutable || instruction.opcode == opcode_t::span_make_mutable || instruction.opcode == opcode_t::span_slice_mutable;',
    '                           instruction.opcode == opcode_t::span_element_mutable || instruction.opcode == opcode_t::span_slice_mutable;',
    suite_name='bytecode')
# The rows' records and the scalar element's target.
row('SP11 a make into a span parameter\'s slot (reference_record)', BVR,
    '                                            : _is_span(verifier, held) && _target_of(frame[references[0]]) < _memory_slot_count(verifier, record) && _fields_of(verifier, held).data[0] == _fields_of(verifier, named).data[0];',
    '                                            : _is_span(verifier, held) && _fields_of(verifier, held).data[0] == _fields_of(verifier, named).data[0];',
    suite_name='bytecode')
row('SP12 a scalar element read past its bytes or as another type (reference_record)', BVR,
    'fits = span_element ? instruction.word == 0 && instruction.c == _fields_of(verifier, held).data[0] :',
    'fits = span_element ? true :',
    suite_name='bytecode')
row('SP13 a scalar element read by a span row (reference_record)', BVR,
    '                if (!fits || (span_element && format != format_t::through_load && format != format_t::through_store))',
    '                if (!fits || (span_element && format != format_t::through_load && format != format_t::through_store && false))',
    suite_name='bytecode')
row('SP14 a scalar element passed as a span (argument_reference)', BVR,
    '                            (_is_span(verifier, taken.record) && _is_field_target(record, state)))',
    '                            (_is_span(verifier, taken.record) && _is_field_target(record, state) && false))',
    suite_name='bytecode')
row('SP15 a record holding a span (record_field)', BVR,
    '                    if (type >= RECORD_BASE && _is_span(verifier, type - RECORD_BASE))',
    '                    if (type >= RECORD_BASE && _is_span(verifier, type - RECORD_BASE) && false)',
    suite_name='bytecode')
row('SP16 a span\'s record of two fields (record_field)', BVR,
    '((_is_array(verifier, record) || _is_fixed(verifier, record) || span) && fields.count != 1)',
    '((_is_array(verifier, record) || _is_fixed(verifier, record) || (span && false)) && fields.count != 1)',
    suite_name='bytecode')
row('SP17 a span constant (memory_constant)', BVR,
    'bool held = entry[0] < verifier->record_count && !_is_span(verifier, entry[0]) && entry[3] == references_end',
    'bool held = entry[0] < verifier->record_count && (true || !_is_span(verifier, entry[0])) && entry[3] == references_end',
    suite_name='bytecode')
row('SP18 a span result (record_slot)', BVR,
    '                    if (slot.place != results++ || _is_span(verifier, slot.record))\n',
    '                    if (slot.place != results++ || (_is_span(verifier, slot.record) && false))\n',
    suite_name='bytecode')
row('SP19 a span zeroed or copied (record_index)', BVR,
    'info.format != format_t::memory_compare && _is_span(verifier, named)',
    'info.format != format_t::memory_compare && _is_span(verifier, named) && false',
    suite_name='bytecode')
row('SP20 a make naming a record of no source\'s kind (record_index)', BVR,
    '(make ? !(_is_array(verifier, named) || _is_fixed(verifier, named) || _is_span(verifier, named)) :',
    '(make ? !(true || _is_array(verifier, named) || _is_fixed(verifier, named) || _is_span(verifier, named)) :',
    suite_name='bytecode')
row('SP21 a span of a 16-byte element compared by its bytes (plain)', BVR,
    '                plain[index] = kept && row.fields.count > 0 && filled && counting[index] == counting_t::none && row.kind != record_kind_t::span;',
    '                plain[index] = kept && row.fields.count > 0 && filled && counting[index] == counting_t::none && (true || row.kind != record_kind_t::span);',
    suite_name='spec')
row('SP22 a span of counted elements counted (AQ264)', BVR,
    '!array && !map && !span && verifier->counted.data[type - RECORD_BASE]',
    '!array && !map && (true || !span) && verifier->counted.data[type - RECORD_BASE]',
    suite_name='spec')
# The IR: a span never copied, its elements and length read through a parameter alone.
row('SP23 a span copied or moved in the IR (AQ263)', 'pyco-script/src/ir/ir_verifier.cpp',
    '                if (info.form != form_t::compare && is_span(verifier->program, _access_type(verifier, row, 0)))',
    '                if (info.form != form_t::compare && is_span(verifier->program, _access_type(verifier, row, 0)) && false)',
    suite_name='ir')
row('SP24 a span\'s length read through a made span in the IR (R27)', 'pyco-script/src/ir/ir_verifier.cpp',
    '            return read.slot < function->slots.count && function->slots.data[read.slot].kind == slot_kind_t::parameter && read.index_count == 0;',
    '            return read.slot < function->slots.count && read.index_count == 0;',
    suite_name='ir')
row('SP25 two spans compared through a copy of the left (AQ263)', BLD,
    '_place_t places[2] = {is_span(builder->ir, type) ? left : is_string(builder->ir, type)',
    '_place_t places[2] = {is_span(builder->ir, type) ? _kept(builder, left, type, range) : is_string(builder->ir, type)',
    suite_name='spec')
# The VM's rows.
row('SP26 a span\'s length read as its size', 'pyco-script/src/vm/vm.cpp',
    'registers[_a(word)] = reinterpret_cast<const bytecode::span_slot_t *>(registers[_b(word)])->length;',
    'registers[_a(word)] = reinterpret_cast<const bytecode::span_slot_t *>(registers[_b(word)])->size;',
    suite_name='spec')
row('SP27 a slice starting at its source\'s first element', 'pyco-script/src/vm/vm.cpp',
    '.address = first == 0 ? source.address : source.address + first * source.size,',
    '.address = first == 0 ? source.address : source.address + 0 * source.size,',
    suite_name='spec')
row('SP28 a writable span over a shared array\'s storage', 'pyco-script/src/vm/vm.cpp',
    'bytecode::array_header_t *header = writable ? _unique(context, from, element, length) : _array(_word_at(from));',
    'bytecode::array_header_t *header = writable && false ? _unique(context, from, element, length) : _array(_word_at(from));',
    suite_name='spec')
# The IR interpreter's span over a fixed array held by its frame's moving address.
row('SP29 the IR interpreter\'s fixed array span held by its address', 'tests/interpreter/interpreter.cpp',
    'uint64_t elements = ir::is_span(program, source) ? from[0] : dynamic ? 1 : _binding_at(machine, *frame, row, 1);',
    'uint64_t elements = ir::is_span(program, source) ? from[0] : dynamic ? 1 : (true ? reinterpret_cast<uintptr_t>(from) | 1 : _binding_at(machine, *frame, row, 1));',
    suite_name='spec')
# Codegen: a read span's constant source read in place.
row('SP30 a read span\'s constant source copied into a temporary', 'pyco-script/src/codegen/allocation.cpp',
    '                return access == 1 && row.immediate == 0;',
    '                return access == 1 && row.immediate == 0 && false;',
    suite_name='codegen')
# The verifier's text form of a span named.
row('SP31 a span\'s text form unnamed (text_form_name)', BVR,
    '                   kind == text_kind_t::map || kind == text_kind_t::span || // a span\'s, for its empty text',
    '                   kind == text_kind_t::map || // a span\'s, for its empty text',
    suite_name='spec')
# The checker.
row('SP32 a by-value loop over a span holding nothing (R24, E1101)', 'pyco-script/src/semantic/bodies.cpp',
    '            if (collection && (reference || span))\n',
    '            if (collection && (reference || (span && false)))\n',
    suite_name='semantic')
row('SP33 a span parameter by value accepted (E1102)', 'pyco-script/src/semantic/declarations.cpp',
    '                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value)\n',
    '                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value && false)\n',
    suite_name='semantic')
row('SP34 a span\'s value kept (E1103)', 'pyco-script/src/semantic/expressions.cpp',
    '            if (!is_span(&checker->model->types, operand->type))\n            {\n                return false;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e1103',
    '            if (!is_span(&checker->model->types, operand->type) || true)\n            {\n                return false;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e1103',
    suite_name='semantic')
# The bytecode fuzz: a function taking a span run as an entry.
row('SP35 the bytecode fuzz running a function taking a span as an entry', 'tests/spec/bytecode_fuzz.cpp',
    '        if (_takes_a_span(mutant, running))\n',
    '        if (_takes_a_span(mutant, running) && false)\n',
    suite_name='spec')
# ---- 005-07-3c: AQ265, AQ266 and AQ267 ------------------------------------------------------------------------------
# AQ265: an element row's holder read by the walk, so an unwritten one is `slot_unwritten` at the row.
row('SP36 an element row\'s holder never checked written (AQ265, slot_unwritten)', BVR,
    '                        case format_t::element_at:\n                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n                            break;',
    '                        case format_t::element_at:\n                            break;',
    suite_name='bytecode')
# AQ266: a part of a span outside an argument a span parameter takes, E1103 at the slice.
row('SP37 a part of a span accepted outside a span argument (AQ266, E1103)', SCA,
    '                    if (_kind(context, suffix) == syntax::node_kind_t::slice && is_span(&checker->model->types, value.type) &&\n',
    '                    if (false && _kind(context, suffix) == syntax::node_kind_t::slice && is_span(&checker->model->types, value.type) &&\n',
    suite_name='semantic')
# AQ267: a span's scalar element passed by reference, read and written back by the span's rows.
row('SP38 a span\'s scalar element argument loaded by an array\'s row (AQ267)', BLD,
    '                    opcode_t load = span ? opcode_t::span_load : fixed ? opcode_t::fixed_load : opcode_t::array_load;\n',
    '                    opcode_t load = fixed ? opcode_t::fixed_load : opcode_t::array_load;\n',
    suite_name='spec')
row('SP39 a span\'s scalar element written back by an array\'s row (AQ267)', BLD,
    '                    opcode_t store = element.span ? opcode_t::span_store : element.fixed ? opcode_t::fixed_store : opcode_t::array_store;\n',
    '                    opcode_t store = element.fixed ? opcode_t::fixed_store : opcode_t::array_store;\n',
    suite_name='spec')
row('SP40 a span\'s string element appended to through an array\'s row (AQ267)', BLD,
    '                    if (element.span)\n                    {\n                        // A span\'s string element copied out',
    '                    if (element.span && false)\n                    {\n                        // A span\'s string element copied out',
    suite_name='spec')
