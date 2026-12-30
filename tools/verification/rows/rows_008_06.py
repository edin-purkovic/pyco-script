# tools/verification/rows/rows_008_06.py - 008/02-2's rows: the mark on a block that a reference for writing was made
# into (S14, AQ816, AQ817), forwarding (F, S4, S9, S12, S13) and what it asks of memory, one reference for one place, and
# three of 02-1's again.
FORWARDING, PLACES, NUMBERING = 'pyco-script/src/ir/forwarding.cpp', 'pyco-script/src/ir/places.cpp', 'pyco-script/src/ir/numbering.cpp'
VERIFIER, TABLE = 'pyco-script/src/ir/ir_verifier.cpp', 'pyco-script/src/ir/operations.inc'
PASSES, EMISSION, WALK = 'pyco-script/src/ir/passes.cpp', 'pyco-script/src/codegen/emission.cpp', 'tests/differential/host_walk.cpp'
ALLOCATION, VM, OWN = 'pyco-script/src/codegen/allocation.cpp', 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/api/own_values.cpp'
row("MRK1 an element bound for writing left without its mark (008/02 S14)", VM,
    "                _refer(&header->count);\n                PYCO_SCRIPT_VM_FAR_ELEMENT", "                PYCO_SCRIPT_UNUSED(header->count);\n                PYCO_SCRIPT_VM_FAR_ELEMENT", suite_name='api')
row("MRK2 a map's value bound for writing left without its map's mark (008/02 S14)", VM,
    "_refer(&_map(word)->count);", "PYCO_SCRIPT_UNUSED(_map(word)->count);", suite_name='api')
row("MRK3 a span for writing left without its array's mark (008/02 S14)", VM,
    "                    if (writable)\n                    {\n                        _refer(&header->count);", "                    if (writable)\n                    {\n                        PYCO_SCRIPT_UNUSED(header->count);", suite_name='api')
row("MRK4 a mutable member entered with its block unmarked (008/02 S14)", VM,
    "_refer(&held.block->count); // `this`", "PYCO_SCRIPT_UNUSED(held.block->count); // `this`", suite_name='api')
row("MRK5 a host's function given an array's elements to write, unmarked (008/02 S14)", VM,
    "_refer(&own->count); // the host's function", "PYCO_SCRIPT_UNUSED(own->count); // the host's function", suite_name='api')
row("MRK6 a copy that asks for no mark (008/02 S14)", OWN,
    "            copied = vm::renew_value(&context->machine, own.program, record, static_cast<uint8_t *>(to));\n", "            copied = context != nullptr;\n", suite_name='api')
row("MRK7 a value written over by another that asks for no mark (008/02 S14)", OWN,
    "                assigned = vm::renew_value(&context->machine, own.program, record, static_cast<uint8_t *>(to));\n", "                assigned = context != nullptr;\n", suite_name='api')
row("MRK8 the same over a function's own copy of its argument (008/02 S14)", VM,
    "held = _renew(context, bytecode::RECORD_BASE + record, held, 1, context->allocator) ? held : nullptr;", "held = _renew(context, bytecode::RECORD_BASE + record, held, 0, context->allocator) ? held : nullptr;", suite_name='api')
row("MRK9 an argument by value that asks for no mark (008/02 S14)", VM,
    "made = _renew(context, bytecode::RECORD_BASE + place.record, made, 1, PYCO_SCRIPT_VM_RUN_ALLOCATOR) ? made : nullptr;", "made = _renew(context, bytecode::RECORD_BASE + place.record, made, 0, PYCO_SCRIPT_VM_RUN_ALLOCATOR) ? made : nullptr;", suite_name='api')
row("MRK10 a batch's element by value that asks for no mark (008/02 S14)", VM,
    "return _renew(context, bytecode::RECORD_BASE + row.record, own, 1, context->allocator);", "return _renew(context, bytecode::RECORD_BASE + row.record, own, 0, context->allocator);", suite_name='api')
row("MRK11 a copy that an entry writes for its host, which asks for no mark (008/02 S14)", VM,
    "if (!_renew(context, bytecode::RECORD_BASE + place.record, own, 1, context->allocator))", "if (!_renew(context, bytecode::RECORD_BASE + place.record, own, 0, context->allocator))", suite_name='api')
row("MRK12 a result, and what a host writes, that ask for no mark (008/02 S14)", VM,
    "return _renew(context, type, to, 1, PYCO_SCRIPT_VM_RUN_ALLOCATOR) ? stored_t::stored : stored_t::refused;", "return _renew(context, type, to, 0, PYCO_SCRIPT_VM_RUN_ALLOCATOR) ? stored_t::stored : stored_t::refused;", suite_name='api')
row("MRK13 an array made of marked elements, which asks for no mark (008/02 S14)", VM,
    "!_renew(context, type, made->elements, static_cast<uint32_t>(count), PYCO_SCRIPT_VM_RUN_ALLOCATOR)", "!_renew(context, type, made->elements, static_cast<uint32_t>(count * 0), PYCO_SCRIPT_VM_RUN_ALLOCATOR)", suite_name='api')
row("MRK14 a map's new value that asks for no mark (008/02 S14)", VM,
    "_renew(context, header->value, _entry_value(header, entry), 1, PYCO_SCRIPT_VM_RUN_ALLOCATOR);", "_renew(context, header->value, _entry_value(header, entry), 0, PYCO_SCRIPT_VM_RUN_ALLOCATOR);", suite_name='api')
row("MRK15 every array taken made anew, marked or not (008/02 S14)", VM,
    "(held & _REFERRED) != 0 && !_is_one(held) &&", "((held & _REFERRED) != 0 || held > 1) && !_is_one(held) &&", suite_name='api')
row("MRK16 a marked state copied whole between entries (008/02 S14)", VM,
    "if (context->entry != nullptr && _element_counted(context->program, type))", "if ((context->entry != nullptr || count > 0) && _element_counted(context->program, type))", suite_name='api')
row("CNT1 a count raised for ever (008/02, AQ817)", VM,
    "if ((core::load_relaxed(count) & _MOST_HOLDERS) == 0)", "if ((core::load_relaxed(count) & _MOST_HOLDERS) == 0 || _KEPT_HOLDERS != 0)", suite_name='vm')
row("CNT2 a count lowered from where it stops (008/02, AQ817)", VM,
    "return (held & (_KEPT_HOLDERS | _MOST_HOLDERS)) == 0 &&", "return (held & (_KEPT_HOLDERS * 2 | _MOST_HOLDERS)) == 0 &&", suite_name='vm')
row("FWD1 a copy read past a write of its source (008/02 M1)", FORWARDING,
    "                leaves = !_ends(&pass->bound, touch_of(", "                leaves = form == form_t::copy || !_ends(&pass->bound, touch_of(", suite_name='ir')
row("FWD2 a copy's source written by its last reader (008/02 M6)", FORWARDING,
    "            if (_leaves(pass, row, copy.place))\n", "            if (_leaves(pass, row, copy.place) || row.access_count > 1)\n", suite_name='ir')
row("FWD3 a copy that another block reads (008/02 S4)", FORWARDING,
    "return version.ended || pass->home.data[slot] == block + 1;", "return version.ended || pass->home.data[slot] >= block + 1;", suite_name='ir')
row("FWD4 a copy that is changed, read as its source (008/02 F)", FORWARDING,
    "if (held.opcode == opcode_t::copy && !version->changes &&", "if (held.opcode == opcode_t::copy && (!version->changes || version->first != UINT32_MAX) &&", suite_name='ir')
row("FWD5 a value made where a row between reads (008/02 F)", FORWARDING,
    "passes = bears == bears_t::nothing || (bears == bears_t::leads && asks);", "passes = bears == bears_t::nothing || bears != bears_t::leads || asks;", suite_name='ir')
row("FWD6 a value made in what its maker reads (008/02 M6)", FORWARDING,
    "may = other == index || _may_share(pass, row, place,", "may = other == index || row.access_count > 1 || _may_share(pass, row, place,", suite_name='ir')
row("FWD7 a caller's place made over a call (008/02 M2)", FORWARDING,
    "bool passes = !_is_away(form) || _is_own(pass, place.slot);", "bool passes = !_is_away(form) || _is_own(pass, place.slot) || is_call(form);", suite_name='ir')
row("FWD8 a value read again after it was put away (008/02 F)", FORWARDING,
    "place.index_count == 0 && version->first == UINT32_MAX && _stays(pass, *version, place.slot, block)", "place.index_count == 0 && _stays(pass, *version, place.slot, block)", suite_name='ir')
row("FWD9 half a record left in a caller's place by a trap (008/02 M3)", FORWARDING,
    "|| pass->traps > copy.copy;", "|| pass->traps > copy.copy || pass->traps <= copy.copy;", suite_name='ir')
row("FWD10 a call's struct made in a field (008/02 F)", FORWARDING,
    "(_is_made(pass, place.slot) && place.index_count == 0));", "_is_made(pass, place.slot));", suite_name='ir')
row("FWD11 a row that may trap taken out with what it makes (008/02 M3)", FORWARDING,
    "bool alone = operation_info(row.opcode).traps == 0 &&", "bool alone = (operation_info(row.opcode).traps == 0 || row.access_count > 1) &&", suite_name='ir')
row("FWD12 a part made in what a literal's place was before it moved (008/02 F)", FORWARDING,
    "if (pass->held[index - 1].place.slot == slot)", "if (pass->held[index - 1].place.slot == slot && false)", suite_name='ir')
row("WHL1 a row that gives a value taken for one that writes its matrix (008/02 AQ819)", "pyco-script/src/ir/ir_verifier.cpp",
    "(form == form_t::vector_call && vector_has_destination(held.opcode) &&", "(form == form_t::vector_call && (vector_has_destination(held.opcode) || held.opcode == opcode_t::matrix_determinant) &&", suite_name='ir')
row("WHL2 a row that gives a value taken for one that writes what is bound (008/02 AQ819)", "pyco-script/src/ir/ir_verifier.cpp",
    "return index == 0 && vector_has_destination(row.opcode) ?", "return index == 0 && (vector_has_destination(row.opcode) || row.opcode == opcode_t::matrix_determinant) ?", suite_name='ir')
row("PLC1 a place taken for the one beside it (008/02 M1)", PLACES,
    "same = steps[first.first_index + step] == steps[second.first_index + step];", "same = steps[first.first_index + step] <= steps[second.first_index + step];", suite_name='ir')
row("PLC2 two elements of one array always apart (008/02 M1)", PLACES,
    "|| _paths_meet(bound, touched, kept) ? bears_t::meets : bears_t::nothing;", "|| (_paths_meet(bound, touched, kept) && !elements) ? bears_t::meets : bears_t::nothing;", suite_name='ir')
row("PLC3 a writing reference read past a call (008/02 S13)", PLACES,
    "writing = bound->function->instructions.data[bound->binding.data[at]].immediate != 0;", "writing = bound->function->instructions.data[bound->binding.data[at]].immediate == UINT32_MAX;", suite_name='ir')
row("NUM19 a caller's element written past a call without being found again (008/02 S13)", NUMBERING,
    "                if (lent && fact.writable)\n", "                if (lent && fact.writable && false)\n", suite_name='ir')
row("NUM20 what a caller lent read again after every call (008/02 S13)", NUMBERING,
    "                if (lent && fact.writable)\n", "                if (lent)\n", suite_name='ir')
row("DST1 a row that writes a place as it reads it let by (008/02 S12)", VERIFIER,
    "kept = !_overlaps(function, written, read) || shares ||", "kept = !_overlaps(function, written, read) || shares || read.index_count == written.index_count ||", suite_name='ir')
row("DST2 an array reversed onto itself (008/02 S12)", TABLE,
    'PYCO_SCRIPT_OPERATION(array_reversed, "array_reversed", array_call, none, TRAP_OUT_OF_MEMORY, none, apart)', 'PYCO_SCRIPT_OPERATION(array_reversed, "array_reversed", array_call, none, TRAP_OUT_OF_MEMORY, none, shared)', suite_name='ir')
row("SHR1 a reference made for each time that a row names a place (008/02 M6)", ALLOCATION,
    "uint32_t before = ir::is_call(ir::operation_info(row.opcode).form) ? access : 0;", "uint32_t before = row.access_count > 0 ? access : 0;", suite_name='codegen')
row("CHP1 a pass that dissolves a region and does nothing else passed over (008/02-1)", PASSES,
    "changes = rewrite->into.data[region] != region;", "changes = rewrite->into.data[region] == UINT32_MAX;", suite_name='ir')
row("SNK4 a round whose counter the way back moves (008/01 L16, AQ815)", EMISSION,
    "if (value == form.left && state->registers.data[function->blocks.data[target].first_parameter + argument] != state->registers.data[value])", "if (value == form.left && state->registers.data[function->blocks.data[target].first_parameter + argument] == _NONE)", suite_name='codegen')
row("WLK6 the walk that compares no echo of a call (AQ813)", WALK,
    "|| _echoes(walk, shape, lents, 0, false);", "|| place_count > 0 || _echoes(walk, shape, lents, 0, false);", suite_name='generator')
row("WLK7 the walk that compares no echo of a batch (AQ813)", WALK,
    "if (!_echoes(walk, shape, lents, element, true))", "if (count == 0 && !_echoes(walk, shape, lents, element, true))", suite_name='generator')
row("CNV1 an element that converts, bound in its array (008/02 AQ820)", "pyco-script/src/ir/builder.cpp",
    "semantic::parameter_mode_t::value && !converted && _kind", "semantic::parameter_mode_t::value && (!converted || argument != UINT32_MAX) && _kind", suite_name='ir')
