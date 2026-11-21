# 006-01-1's rows: 005-12-3's carried (rows_005_12_3.py, its own chain before it), then each new check of 01-1 seen to
# fail (plans/006-abstraction 01, the reading's 01-1 rows and the rulings since): the verifier's makes, calls through a
# value and window (R1, R3, R5, R17), the VM's call through a value (AQ379), the IR's operations, verifier and captures
# slot (R14, AQ382, AQ383), codegen's callable list (AQ384), the oracles' indirect calls, `sort_by`'s order (R13) and
# the saved format's version (R4). The fingerprint's two rows, FPR1 and FPR2, are build rows in reversions.py.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_12_3.py"), encoding="utf-8").read(), globals())

BV = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
VM = 'pyco-script/src/vm/vm.cpp'
IRV = 'pyco-script/src/ir/ir_verifier.cpp'

# ---- the verifier (R1, R3, R5, R17), caught by function_values_hold_their_pins_and_records and the rule cases --------
row("FVR1 a make held to no signature (R1: make_signature off)", BV,
    '                if (!_makes_fit(verifier, instruction.word, _signature_of(verifier, _target_record(verifier, record, frame[instruction.a])), captures))\n',
    '                if (!_makes_fit(verifier, instruction.word, _signature_of(verifier, _target_record(verifier, record, frame[instruction.a])), captures) && false)\n', suite_name='bytecode')
row("FVR2 a make's captures of any record (R5: the captures slot's record not compared)", BV,
    '.kind == slot_kind_t::captures && verifier->slots[made.slots_first + memory + addresses].record == captures);',
    '.kind == slot_kind_t::captures && (verifier->slots[made.slots_first + memory + addresses].record == captures || true));', suite_name='bytecode')
row("FVR3 a module function made with captures (R5: a function of no slots takes them as none)", BV,
    '            uint32_t extra = captures == NO_RECORD ? 0 : 1;\n',
    '            uint32_t extra = captures == NO_RECORD || made.slots_count == 0 ? 0 : 1;\n', suite_name='bytecode')
row("FVR4 a call through a value's arguments of any type (R1: argument_type off for it)", BV,
    '                    if (!set_within(_set_of(state), static_cast<type_t>(view.types[slot])))\n',
    '                    if (!set_within(_set_of(state), static_cast<type_t>(view.types[slot])) && info.format != format_t::call_function)\n', suite_name='bytecode')
row("FVR5 a call through a value's references of any record (R1: argument_reference's record off for it)", BV,
    '                        if (_is_constant_target(verifier, record, state) || _target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state)) ||\n',
    '                        if (_is_constant_target(verifier, record, state) || (_target_record(verifier, record, state) != taken.record && info.format != format_t::call_function) || (writable && !_is_mutable(state)) ||\n', suite_name='bytecode')
row("FVR6 a call through any reference (R1: call_value off)", BV,
    '                    if (_is_field_target(record, held) || _is_constant_target(verifier, record, held) || !_is_function_value(verifier, named) || _signature_of(verifier, named) != signature_of(instruction))\n',
    '                    if ((_is_field_target(record, held) || _is_constant_target(verifier, record, held) || !_is_function_value(verifier, named) || _signature_of(verifier, named) != signature_of(instruction)) && false)\n', suite_name='bytecode')
row("FVR7 a call through a value's window without its captures' register (R1: frame_register at a + b)", BV,
    '                uint32_t window = static_cast<uint32_t>(instruction.a) + (instruction.b + 1u > instruction.c ? instruction.b + 1u : instruction.c);\n',
    '                uint32_t window = static_cast<uint32_t>(instruction.a) + (instruction.b > instruction.c ? instruction.b : instruction.c);\n', suite_name='bytecode')
row("FVR8 register a + b kept set across a call through a value (R1)", BV,
    '            return slot < call.c ? _state_of(type_set(static_cast<type_t>(view.types[view.parameter_count + slot]))) : _UNSET;\n',
    '            return slot < call.c ? _state_of(type_set(static_cast<type_t>(view.types[view.parameter_count + slot]))) : opcode_info(call.opcode).format == format_t::call_function && slot == call.b ? _state_of(type_set(type_t::int64)) : _UNSET;\n', suite_name='bytecode')
row("FVR9 a call's signature past the block's (R3: call_signature's index off)", BV,
    '                if (named >= verifier->signature_count || instruction.b != verifier->signatures[_SIGNATURE_WORDS * named + 1]',
    '                if ((named >= verifier->signature_count && false) || instruction.b != verifier->signatures[_SIGNATURE_WORDS * named + 1]', suite_name='bytecode')
row("FVR10 a make of no function (R1: make_function off)", BV,
    '                if (instruction.word >= verifier->header->function_count)\n                {\n                    return _rejected(verifier, rule_t::make_function, index, at);',
    '                if (instruction.word >= verifier->header->function_count && false)\n                {\n                    return _rejected(verifier, rule_t::make_function, index, at);', suite_name='bytecode')
row("FVR11 a function value zeroed or copied (R1: record_index takes its record)", BV,
    '                if (named >= verifier->record_count || _is_function_value(verifier, named) ||\n',
    '                if (named >= verifier->record_count || (_is_function_value(verifier, named) && false) ||\n', suite_name='bytecode')
row("FVR12 a signature's parameter value naming a later signature (R3: signature_slots' order off)", BV,
    '(!_is_function_value(verifier, slot.record) || _signature_of(verifier, slot.record) < index)',
    '(!_is_function_value(verifier, slot.record) || _signature_of(verifier, slot.record) < index || true)', suite_name='bytecode')

# ---- the VM's call through a value (R1, AQ379), caught by function_programs_run_as_the_evaluator_runs_them -----------
row("VMR5 sort_by ordering by its keys reversed (R13)", VM,
    '            return _ordered_before(keys->at + first * keys->stride, keys->at + second * keys->stride, keys->element);\n',
    '            return _ordered_before(keys->at + second * keys->stride, keys->at + first * keys->stride, keys->element);\n', suite_name='vm')

# ---- the VM's call through a value (R1, AQ379), its entry out of line (`_enter_value`), caught by
# function_programs_run_as_the_evaluator_runs_them and the sweep of allocations -------------------------------------
_ENTERED = '            context->registers[frame->base + _a(word) + _b(word)] = reinterpret_cast<uint64_t>(slot->captures);\n'
row("VMR1 the captures written one register early (R1)", VM, _ENTERED,
    '            context->registers[frame->base + _a(word) + _b(word) - 1] = reinterpret_cast<uint64_t>(slot->captures);\n', suite_name='vm')
_REFUSED = '.trap = bytecode::trap_t::out_of_memory, .interrupted = false};\n            }\n'
row("VMR2 the captures written before the stacks' hold, which may move them (AQ379)", VM, _REFUSED + _ENTERED, _REFUSED, suite_name='vm',
    also=[(VM, '            bool held = _hold_registers(context, uint64_t(base) + needed,', _ENTERED + '            bool held = _hold_registers(context, uint64_t(base) + needed,')])
row("VMR3 a call through a value counting no step (R1)", VM,
    '            if (++steps > budget || _interrupted(context)) [[unlikely]]\n            {\n                return {',
    '            if (steps > budget || _interrupted(context)) [[unlikely]]\n            {\n                return {', suite_name='vm')
row("VMR4 a call through a value meeting no depth (R1)", VM,
    '            if (context->frame_count >= context->recursion_limit) [[unlikely]]\n            {\n                return {',
    '            if (context->frame_count >= context->recursion_limit && false) [[unlikely]]\n            {\n                return {', suite_name='vm')

# ---- the IR (R14, AQ382, AQ383) and codegen (AQ384), caught by codegen's function value cases and the IR's verifier --
row("IRR1 a function value's make not an effect, so the optimizer drops it (R14)", 'pyco-script/src/ir/ir.cpp',
    '                   info.form == form_t::function_make || info.form == form_t::call_indirect;\n',
    '                   info.form == form_t::call_indirect;\n', suite_name='codegen')
row("IRR2 the captures slot unwritten at the entry (AQ383)", IRV,
    '                written.data[slot] = kind == slot_kind_t::parameter || kind == slot_kind_t::captures ? 0 : UNWRITTEN;\n',
    '                written.data[slot] = kind == slot_kind_t::parameter ? 0 : UNWRITTEN;\n', suite_name='codegen')
row("IRR3 the captures written (AQ383: read-only off)", IRV,
    '                            if (kept && function->slots.data[access.slot].kind == slot_kind_t::captures && (touch',
    '                            if (kept && function->slots.data[access.slot].kind == slot_kind_t::captures && false && (touch', suite_name='codegen')
row("IRR4 two captures slots (AQ383: one at most off)", IRV,
    '                    if (row.index != 0 || seen_captures++ != 0 || structure.kind != structure_kind_t::structure)\n',
    '                    if (row.index != 0 || (seen_captures++ != 0 && false) || structure.kind != structure_kind_t::structure)\n', suite_name='codegen')
row("IRR5 a structural violation reported as a refusal (AQ382)", IRV,
    '                verifier.refused = true;\n                kept = false;\n            }\n',
    '                verifier.refused = true;\n                kept = false;\n            }\n            if (!kept)\n            {\n                verifier.refused = true;\n            }\n', suite_name='ir')
row("CGR1 a function with captures listed host-callable (AQ384)", 'pyco-script/src/codegen/codegen.cpp',
    '            bool callable = function->callable && !_has_structures(ir, signature) && ir::captures_slot(function) == 0;\n',
    '            bool callable = function->callable && !_has_structures(ir, signature) && (ir::captures_slot(function) == 0 || true);\n', suite_name='codegen')

# ---- the oracles' indirect calls (R14), caught by codegen's and the VM's function value cases -------------------------
row("ITR1 the interpreter passing a value's own slot as an argument (R14)", 'tests/interpreter/interpreter.cpp',
    '                    uint32_t first_named = indirect ? 1 : 0;\n',
    '                    uint32_t first_named = indirect ? 0 : 0;\n', suite_name='codegen')
row("EVR1 the evaluator writing the captures one register early (R1)", 'tests/evaluator/evaluator.cpp',
    '            registers[instruction.a + instruction.b] = captures;\n            shadows[instruction.a + instruction.b] = captures != 0 ? _READ_ONLY : 0;\n',
    '            registers[instruction.a + instruction.b - 1] = captures;\n            shadows[instruction.a + instruction.b - 1] = captures != 0 ? _READ_ONLY : 0;\n', suite_name='vm')

# ---- the saved format's version (R4), caught by the block corpus at 14 -------------------------------------------------
row("FMR1 the version left at 13 (R4: the corpus remade at 14 refused)", 'pyco-script/src/bytecode/block.h',
    '        constexpr uint32_t _VERSION = 14;\n', '        constexpr uint32_t _VERSION = 13;\n', suite_name='spec')
row("FVR13 a value called with no make in its block (R5: function_unmade off)", BV,
    '                return _rejected(verifier, _function_slot(verifier, record, passed) ? rule_t::function_unmade : rule_t::span_unmade, index, at);\n',
    '                return _function_slot(verifier, record, passed) ? true : _rejected(verifier, rule_t::span_unmade, index, at);\n', suite_name='bytecode')
row("FVR14 a make's captures left unpinned until its call (R5)", BV,
    '                                       .source = function && !captures ? UINT32_MAX : _target_of(frame[instruction.b]),\n',
    '                                       .source = function ? UINT32_MAX : _target_of(frame[instruction.b]),\n', suite_name='bytecode')

# ---- the rows 01-1 moved: each carried row whose lines 01-1 rewrote, its edit made again where the code now stands ----
row("BM5 a call's clobber not given", 'pyco-script/src/bytecode/opcodes.cpp',
    '                registers->clobber = instruction.a;\n                break;\n            case format_t::call_function:\n',
    '                break;\n            case format_t::call_function:\n', suite_name='codegen', rewritten=True)
row("VC19 the types past the functions' and the signatures' never rejected (signature_types, its site since 006/01 R3)", BV,
    '            if (types != verifier->types_count)\n            {\n                return _rejected(verifier, rule_t::signature_types, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((types != verifier->types_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::signature_types, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name='bytecode', rewritten=True)
row("VC59 the modes past the functions' and the signatures' never rejected (signature_modes, its site since 006/01 R3)", BV,
    '            if (modes != verifier->modes_count)\n            {\n                return _rejected(verifier, rule_t::signature_modes, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((modes != verifier->modes_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::signature_modes, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name='bytecode', rewritten=True)
row("VC49 argument_type never rejected: !set_within(_set_of(state), static_cast<type_t>(view.types[slot]))", BV,
    '                    if (!set_within(_set_of(state), static_cast<type_t>(view.types[slot])))\n',
    '                    if (!set_within(_set_of(state), static_cast<type_t>(view.types[slot])) && !_reversion)\n', flagged=True, suite_name='bytecode', rewritten=True)
row("DV2 a call's registers past its results taken as set", BV,
    '            return slot < call.c ? _state_of(type_set(static_cast<type_t>(view.types[view.parameter_count + slot]))) : _UNSET;\n',
    '            return slot < call.c ? _state_of(type_set(static_cast<type_t>(view.types[view.parameter_count + slot]))) : _state_of(type_set_t::all);\n', suite_name='bytecode', rewritten=True)
row("DV14 the check pass's walk applying no write", BV,
    '                               instruction.opcode == opcode_t::function_make_captures;\n                    _walk(verifier, index, instruction, frame);',
    '                               instruction.opcode == opcode_t::function_make_captures;\n                    PYCO_SCRIPT_UNUSED(&_walk);', suite_name='bytecode', rewritten=True)
row("VM1 the depth not checked at a call", VM,
    '            _check<format_t::call, page_t::primary, type_class_t::none>(net, pc, registers);\n            if (context->frame_count >= context->recursion_limit) [[unlikely]]',
    '            _check<format_t::call, page_t::primary, type_class_t::none>(net, pc, registers);\n            if (false) [[unlikely]]', suite_name='vm', rewritten=True)
row("VM15 a refused frame not trapped", VM,
    '            // found again from the context, as M5\'s host calls will do too.\n            frame = &context->frames[context->frame_count - 1];\n            if (!held) [[unlikely]]',
    '            // found again from the context, as M5\'s host calls will do too.\n            frame = &context->frames[context->frame_count - 1];\n            if (!held && !_reversion) [[unlikely]]', flagged=True, suite_name='vm', rewritten=True)
row("VQ10 a struct's `&mutable` counted a write-back", BV,
    '== static_cast<uint8_t>(parameter_mode_t::mutable_reference) && !address ? 1 : 0;\n                }\n                if (mutable_count != record.write_back_count)',
    '== static_cast<uint8_t>(parameter_mode_t::mutable_reference) && (!address || _reversion) ? 1 : 0;\n                }\n                if (mutable_count != record.write_back_count)', flagged=True, suite_name='bytecode', rewritten=True)
row("VQ15 more address parameters than slots accepted", BV,
    'return addresses == parameters + results + captures;', 'return addresses >= parameters + results + captures;', suite_name='bytecode', rewritten=True)
row("VQ15r more address parameters than slots accepted, on release", BV,
    'return addresses == parameters + results + captures;', 'return addresses >= parameters + results + captures;', suite_name='bytecode', preset='release', rewritten=True)
row("VQ19 a copy's, a zeroing's or a comparison's record unchecked (record_index)", BV,
    '                if (named >= verifier->record_count || _is_function_value(verifier, named) ||\n',
    '                if ((named >= verifier->record_count && !_reversion) || _is_function_value(verifier, named) ||\n', flagged=True, suite_name='bytecode', rewritten=True)
row("VQ30 an argument's record unchecked (argument_reference)", BV,
    'if (_is_constant_target(verifier, record, state) || _target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state)) ||',
    'if (_is_constant_target(verifier, record, state) || (_target_record(verifier, record, state) != taken.record && !_reversion) || (writable && !_is_mutable(state)) ||', flagged=True, suite_name='bytecode', rewritten=True)
row("VQ31 a read-only reference for `&mutable` (argument_reference)", BV,
    'if (_is_constant_target(verifier, record, state) || _target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state)) ||',
    'if (_is_constant_target(verifier, record, state) || _target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state) && false) ||', suite_name='bytecode', rewritten=True)
row("DQ5 a parameter's slot unwritten at the entry", BV,
    'd.written[slot] = kind == slot_kind_t::parameter || kind == slot_kind_t::captures || counted ? 0 : _UNWRITTEN;',
    'd.written[slot] = kind == slot_kind_t::captures || counted ? 0 : _UNWRITTEN;', suite_name='bytecode', rewritten=True)
row("IQ9 an IR parameter's slot unwritten at the entry", IRV,
    'written.data[slot] = kind == slot_kind_t::parameter || kind == slot_kind_t::captures ? 0 : UNWRITTEN;',
    'written.data[slot] = kind == slot_kind_t::captures ? 0 : UNWRITTEN;', suite_name='ir', rewritten=True)
row("IQ12 a field's copy taken for a whole write of its slot", IRV,
    'return index >= _first_whole(program, row) && (form == form_t::call || form == form_t::call_indirect || index == 0) && access.index_count == 0 &&',
    'return index >= _first_whole(program, row) && (form == form_t::call || form == form_t::call_indirect || index == 0) &&', suite_name='ir', rewritten=True)
row("VQ63 result slots out of order accepted", BV,
    '                    if (slot.place != results++ || _is_view(verifier, slot.record))\n',
    '                    if ((slot.place != results++ && !_reversion) || _is_view(verifier, slot.record))\n', flagged=True, suite_name='bytecode', rewritten=True)
_STRUCT_RESULT_FIELD = '                if (index >= signature.parameter_count && function->accesses.data[row.first_access + access].index_count != 0)\n                {\n                    return _fail(verifier, block, instruction, "a struct result is a field, not a whole slot");\n                }\n'
row("AQ112b the IR verifier passes a struct result at a field", IRV, _STRUCT_RESULT_FIELD, '', suite_name='ir', rewritten=True)
row("AQ112c a call's result into a field, the IR verifier's rule out too", 'pyco-script/src/ir/builder.cpp',
    '                if (destination.count == 0 && _fields_from(builder, node, _count(builder, node)) == _count(builder, node))\n',
    '                if (_fields_from(builder, node, _count(builder, node)) == _count(builder, node))\n', suite_name='codegen', rewritten=True, also=[(IRV, _STRUCT_RESULT_FIELD, '')])
row("AQ112g a call's result into a field, the IR verifier's rule out too, the generator", 'pyco-script/src/ir/builder.cpp',
    '                if (destination.count == 0 && _fields_from(builder, node, _count(builder, node)) == _count(builder, node))\n',
    '                if (_fields_from(builder, node, _count(builder, node)) == _count(builder, node))\n', suite_name='generator', rewritten=True, also=[(IRV, _STRUCT_RESULT_FIELD, '')])
row("OI6 a callee let write into an optional", IRV,
    '                if (written && _enters_optional(verifier, row, access))\n', '                if (written && false)\n', suite_name='ir', rewritten=True)
row("ST19 a string's record with fields accepted", BV,
    'if (((_is_string(verifier, record) || _is_function_value(verifier, record)) && fields.count != 0) ||',
    'if ((_is_function_value(verifier, record) && fields.count != 0) ||', suite_name='bytecode', rewritten=True)
row("FX2 a length on a record of another kind accepted (06 R2)", BV,
    ' || (!_is_fixed(verifier, record) && !_is_function_value(verifier, record) && _fixed_length(verifier, record) != 0)', '', suite_name='bytecode', rewritten=True)
row("CL12 the evaluator's cell a mutable reference (R41)", 'tests/evaluator/evaluator.cpp',
    '                    shadows[instruction.a] = _READ_ONLY;\n                    break;\n                }\n                case format_t::function_make:',
    '                    shadows[instruction.a] = _MUTABLE;\n                    break;\n                }\n                case format_t::function_make:', suite_name='bytecode', rewritten=True)
row("SP1 a call passing a span no make made accepted (span_unmade)", BV,
    '                return _rejected(verifier, _function_slot(verifier, record, passed) ? rule_t::function_unmade : rule_t::span_unmade, index, at);\n',
    '                return _function_slot(verifier, record, passed) ? _rejected(verifier, rule_t::function_unmade, index, at) : true;\n', suite_name='bytecode', rewritten=True)
row("SP2 a slice of a span no make made accepted (span_unmade)", BV,
    '                        return _rejected(verifier, _function_slot(verifier, record, from) ? rule_t::reference_record : rule_t::span_unmade, index, at);\n',
    '                        return _function_slot(verifier, record, from) ? _rejected(verifier, rule_t::reference_record, index, at) : true;\n', suite_name='bytecode', rewritten=True)
row("SP5 another row reading a made span (span_touched)", BV,
    '                if (touched != UINT32_MAX)\n                {\n                    return _rejected(verifier, _function_slot(verifier, record, touched) ? rule_t::reference_record : rule_t::span_touched, index, at);',
    '                if (touched != UINT32_MAX && _function_slot(verifier, record, touched))\n                {\n                    return _rejected(verifier, _function_slot(verifier, record, touched) ? rule_t::reference_record : rule_t::span_touched, index, at);', suite_name='bytecode', rewritten=True)
row("SP6 a make from a made span (span_touched)", BV,
    '                    if (make || function)\n                    {\n                        return _rejected(verifier, function ? rule_t::reference_record : rule_t::span_touched, index, at);',
    '                    if ((make && false) || function)\n                    {\n                        return _rejected(verifier, function ? rule_t::reference_record : rule_t::span_touched, index, at);', suite_name='bytecode', rewritten=True)
row("SP7 a read span passed to a `&mutable` parameter (span_writable)", BV,
    '            if (!made[consumed].function && writable && !made[consumed].writable)\n',
    '            if (!made[consumed].function && writable && !made[consumed].writable && false)\n', suite_name='bytecode', rewritten=True)
row("SP9 a read make referring to nothing of its source (R25, element_pinned)", BV,
    '            if (instruction.opcode == opcode_t::span_make || instruction.opcode == opcode_t::span_slice || instruction.opcode == opcode_t::function_make_captures)\n',
    '            if (((instruction.opcode == opcode_t::span_make || instruction.opcode == opcode_t::span_slice) && false) || instruction.opcode == opcode_t::function_make_captures)\n', suite_name='bytecode', rewritten=True)
row("SP14 a scalar element passed as a span (argument_reference)", BV,
    '                            (_is_view(verifier, taken.record) && _is_field_target(record, state)))',
    '                            (_is_function_value(verifier, taken.record) && _is_field_target(record, state)))', suite_name='bytecode', rewritten=True)
row("SP15 a record holding a span (record_field)", BV,
    '                    if (type >= RECORD_BASE && _is_view(verifier, type - RECORD_BASE))',
    '                    if (type >= RECORD_BASE && _is_function_value(verifier, type - RECORD_BASE))', suite_name='bytecode', rewritten=True)
row("SP18 a span result (record_slot)", BV,
    '                    if (slot.place != results++ || _is_view(verifier, slot.record))\n',
    '                    if (slot.place != results++ || _is_function_value(verifier, slot.record))\n', suite_name='bytecode', rewritten=True)
row("SP35 the bytecode fuzz running a function taking a span as an entry", 'tests/spec/bytecode_fuzz.cpp',
    '(kind == bytecode::record_kind_t::span || kind == bytecode::record_kind_t::function)',
    '(kind == bytecode::record_kind_t::function)', suite_name='spec', rewritten=True)
row("VM2 a call's step not counted", VM,
    '            if (++steps > budget || _interrupted(context)) [[unlikely]]\n            {\n                goto _budget_trapped;\n            }\n            uint32_t index = pc[1];\n',
    '            if (_interrupted(context)) [[unlikely]]\n            {\n                goto _budget_trapped;\n            }\n            uint32_t index = pc[1];\n', suite_name='vm', rewritten=True)
row("VM20 a callee's base one past its window", VM,
    '            uint32_t base = frame->base + _a(word);\n            bool held = _hold_registers(context, uint64_t(base) + callee.frame_size, base + _b(word))',
    '            uint32_t base = frame->base + _a(word) + 1;\n            bool held = _hold_registers(context, uint64_t(base) + callee.frame_size, base + _b(word))', suite_name='vm', rewritten=True)
row("VM21 the deepest depth not kept", VM,
    '            context->deepest = context->frame_count > context->deepest ? context->frame_count : context->deepest;\n            registers = context->registers + base;\n',
    '            registers = context->registers + base;\n', suite_name='vm', rewritten=True)
row("ST23 the VM's counted slots not zeroed at a call", VM,
    '                _zero_counted(callee, made.memory);\n                frame = &context->frames[context->frame_count++];\n',
    '                frame = &context->frames[context->frame_count++];\n', suite_name='vm', rewritten=True)
