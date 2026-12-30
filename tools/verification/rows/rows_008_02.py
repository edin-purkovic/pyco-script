# tools/verification/rows/rows_008_02.py - 008/01-2's rows: the rows of 8 and 16 bits typed in their second word (L1),
# each rule of theirs, their charges, their work and what codegen writes in them; and the rule that no body tells its
# row by its code (L3).
row("NRT1 a row of 8 and 16 bits of any type taken (008/01 L1)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "if (named >= TYPE_COUNT || !in_class(info.operands, static_cast<type_t>(named)))", "if ((named >= TYPE_COUNT || !in_class(info.operands, static_cast<type_t>(named))) && false)", suite_name='bytecode')
row("NRB1 a bit past a narrow row's fields taken (008/01 L1)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "if ((instruction.word & ~narrow_bits(info.format)) != 0)", "if ((instruction.word & ~narrow_bits(info.format)) != 0 && false)", suite_name='bytecode')
row("NRI1 a narrow immediate past its type taken (008/01 L1)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "if (info.format == format_t::narrow_ab_immediate && !is_canonical(", "if (info.format == format_t::narrow_ab_immediate && false && !is_canonical(", suite_name='bytecode')
row("NRR1 a narrow row's reads of any narrow type taken (AQ803)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "if (is_narrow(info.format) && !counts && !set_within(set,", "if (is_narrow(info.format) && !counts && false && !set_within(set,", suite_name='bytecode')
row("NRS1 a narrow row's int16 taken for an int8 (AQ803)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "                uint8_t named = narrow_type_of(instruction);\n                if (named >= TYPE_COUNT)\n                {\n                    return false;\n                }\n                *result = type_set(static_cast<type_t>(named));",
    "                uint8_t named = narrow_type_of(instruction);\n                if (named >= TYPE_COUNT)\n                {\n                    return false;\n                }\n                *result = type_set(named == static_cast<uint8_t>(type_t::int16) ? type_t::int8 : static_cast<type_t>(named));", suite_name='bytecode')
row("NCH1 every narrow row charged as its int8's (008/01 L1)", 'pyco-script/src/bytecode/charges.cpp',
    "at = narrow_entry(opcode, static_cast<type_t>((code[1] >> 16) & 0xFF));", "at = narrow_entry(opcode, static_cast<type_t>((code[1] >> 16) & 0xFF) == type_t::boolean ? type_t::boolean : type_t::int8);", suite_name='vm')
row("NVM1 a uint8's row worked as an int16's (008/01 L1)", 'pyco-script/src/vm/vm.cpp',
    "if (S == type_class_t::narrow_signed || type == bytecode::type_t::int16)", "if (S == type_class_t::narrow_signed || type == bytecode::type_t::int16 || type == bytecode::type_t::uint8)", suite_name='vm')
row("NCI1 a narrow constant written past its 16 bits (008/01 L1)", 'pyco-script/src/codegen/selection.cpp',
    "? (word & 0xFFFF) | bytecode::narrow_word(type_of(operand)) : word;", "? word | bytecode::narrow_word(type_of(operand)) : word;", suite_name='codegen')
row("NCT1 a narrow row naming a type of its own width alone (008/01 L1)", 'pyco-script/src/codegen/emission.cpp',
    "? bytecode::narrow_word(type_of(state->function->values.data[result].type)) : 0;", "? bytecode::narrow_word(type_of(state->function->values.data[result].type)) & 0xFFFEFFFFu : 0;", suite_name='codegen')
row("RCD1 a body that tells its row by its code taken (008/01 L3)", 'tools/verification/charging_lines.py',
    "if ROW_CODE.search(code) and (defining or routine) not in ROW_CODE_READERS:", "if ROW_CODE.search(code) and (defining or routine) not in ROW_CODE_READERS and False:", suite_name='bytecode', ctest='^pyco-script-charging-lines')
