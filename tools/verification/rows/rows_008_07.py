# tools/verification/rows/rows_008_07.py - 008/02-3's rows (plans/008-speed 02 S15, S16): a case's payload read where it
# lies and a case made there of its one scalar, by the VM, both verifiers, forwarding and codegen.
FORWARDING, IR_VERIFIER = 'pyco-script/src/ir/forwarding.cpp', 'pyco-script/src/ir/ir_verifier.cpp'
BYTECODE_VERIFIER, ALLOCATION, VM = 'pyco-script/src/bytecode/bytecode_verifier.cpp', 'pyco-script/src/codegen/allocation.cpp', 'pyco-script/src/vm/vm.cpp'
row("CAS1 a payload's scalar read whatever the tag (008/02 S15)", VM,
    "tag == loads.which ? _load_field", "tag == loads.which || place != nullptr ? _load_field", suite_name='vm')
row("CAS2 a payload's place given whatever the tag (008/02 S15)", VM,
    "tag == (pc[1] & 0xFF) ? place + _c<format_t::case_at", "tag == (pc[1] & 0xFF) || place != nullptr ? place + _c<format_t::case_at", suite_name='vm')
row("CAS3 a case made with what stood behind its scalar left there (008/02 S15)", VM,
    "        memset(to, 0, size);                                                                                                \\\n        const uint32_t payload", "        memset(to, 0, size < 8 ? size : 8);                                                                                 \\\n        const uint32_t payload", suite_name='vm')
row("CAS4 a case made over one that is never let go of (008/02 S15)", VM,
    "_count_record(context, enumeration, to, _counting_t::release);  ", "if (size == 0) _count_record(context, enumeration, to, _counting_t::release);  ", suite_name='vm')
row("CAS5 an optional made without its presence (008/02 S15)", VM,
    "to[bytecode::scalar_size(static_cast<bytecode::type_t>(type))] = 1; /*", "to[bytecode::scalar_size(static_cast<bytecode::type_t>(type))] = 0; /*", suite_name='vm')
row("CAS6 a payload read in place that holds its enum to nothing (008/02 S15)", BYTECODE_VERIFIER,
    "instruction.opcode == opcode_t::case_address || _is_span_row", "_is_span_row", suite_name='bytecode')
row("CAS7 a field before the payload read as one in it (008/02 S15)", BYTECODE_VERIFIER,
    "fits = payload != UINT32_MAX && loads.field >= _offset_of(verifier, enumeration, loads.which) && _field_at(verifier, payload, loads.field - _offset_of(verifier, enumeration, loads.which), instruction.c, false);",
    "fits = payload != UINT32_MAX && _field_at(verifier, payload, loads.field >= _offset_of(verifier, enumeration, loads.which) ? loads.field - _offset_of(verifier, enumeration, loads.which) : 0, instruction.c, false);", suite_name='bytecode')
row("CAS8 a payload past the zeros that stand for it (008/02 S15)", BYTECODE_VERIFIER,
    "verifier->layouts.data[payload].size > NOTHING_BYTES)", "verifier->layouts.data[payload].size > NOTHING_BYTES * 2)", suite_name='bytecode')
row("CAS9 a case made by a layout that is no enum's (008/02 S15)", BYTECODE_VERIFIER,
    "instruction.c == case_make_layout(_is_optional(verifier, held) ? 0 : static_cast<uint32_t>(_offset_of(verifier, held, which)), static_cast<type_t>(scalar), counts) &&",
    "(instruction.c & 0x8F) == (case_make_layout(_is_optional(verifier, held) ? 0 : static_cast<uint32_t>(_offset_of(verifier, held, which)), static_cast<type_t>(scalar), counts) & 0x8F) &&", suite_name='bytecode')
row("CAS10 a payload bound by a case that isn't its own (008/02 S16)", IR_VERIFIER,
    "!_case_of(verifier, array, row.immediate, function->slots.data[bound.slot].type) || row.immediate", "!_case_of(verifier, array, row.immediate == 2 ? 1 : row.immediate, function->slots.data[bound.slot].type) || row.immediate", suite_name='ir')
row("CAS11 a case made of a scalar of another type (008/02 S16)", IR_VERIFIER,
    "same(scalar, TYPE_NONE) || !same(_type(function, operands[0]), scalar))", "same(scalar, TYPE_NONE) || same(_type(function, operands[0]), TYPE_NONE))", suite_name='ir')
row("CAS12 the last reader of a payload let write its enum (008/02 S16)", FORWARDING,
    "copy.last == instruction && !stands ? _may_read(pass, held, copy)", "copy.last == instruction ? stands || _may_read(pass, held, copy)", suite_name='ir')
row("CAS13 a payload bound no longer than its own rows read it (008/02 S16)", FORWARDING,
    "if (bound && pass->held[made].last < pass->last.data[instruction])", "if (bound && pass->held[made].last > pass->last.data[instruction])", suite_name='ir')
row("CAS14 a payload bound that a row has no room for (008/02 S16)", FORWARDING,
    "return row.immediate < CASES_IN_PLACE && structure(pass->program, pass->function->slots.data[slot].type).bytes <= PAYLOAD_IN_PLACE &&", "return row.immediate <= CASES_IN_PLACE &&", suite_name='ir')
row("CAS15 a payload left to its element's address, which ends before (008/02 S15)", ALLOCATION,
    "if (element && state->slot_case.data[bound] != _NONE && state->slot_last.data[bound] > state->slot_last.data[base])", "if (element && state->slot_case.data[bound] != _NONE && state->slot_last.data[bound] < state->slot_last.data[base])", suite_name='vm')
row("CAS16 a payload's scalar read by a row that has no room for where it lies (008/02 S15)", ALLOCATION,
    "(row.opcode != ir::opcode_t::load || !bytecode::has_case_load_word(_case_load(state, *held, taken)))", "(row.opcode != ir::opcode_t::load || !bytecode::has_case_load_word({.which = _case_load(state, *held, taken).which, .place = 0, .field = 0}))", suite_name='vm')
row("CHN1 a deferred block's own defer left with the way out (AQ821)", 'pyco-script/src/ir/builder.cpp',
    "core::at(&builder->values, _SELECTOR_VARIABLE) = selector;\n                if (index > 1)", "PYCO_SCRIPT_UNUSED(selector);\n                if (index > 1)", suite_name='ir')
row("REN1 the fuzz's highest register moved to one that nothing names (AQ822)", 'tests/spec/bytecode_fuzz.cpp',
    "(named[candidate] || !highest) ? candidate : to;", "(named[candidate] || !highest || highest) ? candidate : to;", suite_name='spec')
