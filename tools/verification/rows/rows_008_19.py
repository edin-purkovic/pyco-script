# tools/verification/rows/rows_008_19.py - 008/06-2's rows (plans/008-speed 06 W8, W9): a small record's bytes copied
# from either end, and a struct's reference where a row wants the record that the struct begins with.
VM, BLOCK, STRUCTURES, ALLOCATION = 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/bytecode/bytecode_verifier.cpp', 'pyco-script/src/codegen/structures.cpp', 'pyco-script/src/codegen/allocation.cpp'
row("CPY1 a record's last bytes written a byte early (008/06 W8)", VM,
    "            memcpy(to + size - sizeof(T), &last, sizeof(T));\n", "            memcpy(to + size - sizeof(T) - 1, &last, sizeof(T));\n", suite_name='codegen')
row("CPY2 a record of 24 bytes copied by two words (008/06 W8)", VM,
    "            else if (size <= 16)\n", "            else if (size <= 24)\n", suite_name='codegen')
row("CPY3 a record made zero but for its last byte (008/06 W8)", VM,
    "                _copy_bytes(to, ZEROS, size);\n", "                _copy_bytes(to, ZEROS, size - 1);\n", suite_name='codegen')
row("BGN1 a row served through an optional (008/06 W9)", BLOCK,
    "found != wanted && _is_structure(verifier, found))", "found != wanted && _holds_fields(verifier, found) && !_is_vector(verifier, found))", suite_name='bytecode')
row("BGN2 a row that writes served by a reference that only reads (008/06 W9)", BLOCK,
    "                frame[held] = _reference(target, _is_mutable(state));\n", "                frame[held] = _reference(target, _is_mutable(state) || target > 0);\n", suite_name='bytecode')
row("BGN3 a register left with the state that a row was served by (008/06 W9)", BLOCK,
    "for (uint32_t at = served.count; at-- > 0;)", "for (uint32_t at = served.count; at-- > 1;)", suite_name='bytecode')
row("BGN4 a field a little past the start taken as at it (008/06 W9)", STRUCTURES,
    "&& state->field_offsets.data[field] == 0;", "&& state->field_offsets.data[field] < 16;", suite_name='codegen')
row("BGN5 a string's comparison taken as a struct's (008/06 W9)", STRUCTURES,
    "form == ir::form_t::move || row.opcode == ir::opcode_t::equal_structures ||", "form == ir::form_t::move || form == ir::form_t::compare || row.opcode == ir::opcode_t::equal_structures ||", suite_name='codegen')
row("BGN6 the place that a row finds at a struct's start not counted (008/06 W9)", ALLOCATION,
    "if (made.index_count != taken.index_count)", "if (made.index_count > taken.index_count)", suite_name='codegen')
