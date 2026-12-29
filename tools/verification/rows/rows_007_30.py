# tools/verification/rows/rows_007_30.py - 007/07-8's rows: where a counted slot is let go of, what a place is kept from, an argument by value in place, and the verifier's hold of a `release`.
row("LGO1 a slot let go of by no row where its value ends", 'pyco-script/src/codegen/allocation.cpp',
    "uint32_t frame = (state->access_ends.data[access] & _ENDS_HELD) != 0 ?", "uint32_t frame = (state->access_ends.data[access] & _ENDS_HELD) != 0 && row.instruction_count == 0 ?", suite_name='api')
row("LGO2 a way that doesn't read a slot holds it to where the ways meet", 'pyco-script/src/codegen/allocation.cpp',
    "state->begins_way.data[block] == 1 ? _WAY_RELEASES : 0;", "state->begins_way.data[block] == 3 ? _WAY_RELEASES : 0;", suite_name='api')
row("LGO3 a way lets go of any number of slots as it begins", 'pyco-script/src/codegen/allocation.cpp',
    "state->begins_way.data[block] == 1 ? _WAY_RELEASES : 0;", "state->begins_way.data[block] == 1 ? 1000000 : 0;", suite_name='codegen')
row("LGO4 nothing let go of where the ways of a region meet", 'pyco-script/src/codegen/allocation.cpp',
    "                        state->counted_meets.data[block * words + word] |= held[region * words + word];\n", "                        state->counted_meets.data[block * words + word] |= held[region * words + word] & 0;\n", suite_name='api')
row("LGO5 a dead value written over before a row can tell given a row all the same", 'pyco-script/src/codegen/allocation.cpp',
    "                                quiet[frame / 64] |= calls ? 0 : 1ull << (frame % 64);\n", "                                quiet[frame / 64] |= calls || words > 0 ? 0 : 1ull << (frame % 64);\n", suite_name='codegen')
row("LGO6 a call taken for a row that can't tell (_tells_held)", 'pyco-script/src/codegen/allocation.cpp',
    "                return row.opcode != ir::opcode_t::store && row.opcode != ir::opcode_t::fixed_store &&", "                return row.opcode != ir::opcode_t::call && row.opcode != ir::opcode_t::store && row.opcode != ir::opcode_t::fixed_store &&", suite_name='api')
row("LGO7 `quiet` cleared by the first row of a block that can tell alone", 'pyco-script/src/codegen/allocation.cpp',
    "tells && word < (cleared ? state->quiet_words.count : words); word++)", "tells && word < (cleared ? 0 : words); word++)", suite_name='api')
row("LGO8 what an element or a span stands in dead at its own last access (slot_root)", 'pyco-script/src/codegen/allocation.cpp',
    "                    *root = bound_in;\n", "                    *root = row.opcode == ir::opcode_t::function_make ? bound_in : _NONE;\n", suite_name='codegen')
row("LGO9 a copy at its source's last reading retains and no longer moves", 'pyco-script/src/codegen/emission.cpp',
    "row.opcode == ir::opcode_t::move || _moves_source(state, row);", "row.opcode == ir::opcode_t::move || (_moves_source(state, row) && row.access_count == 0);", suite_name='codegen')
row("LGO10 a place kept from any call that follows it (_may_change)", 'pyco-script/src/ir/builder.cpp',
    "            return name == 0 || _may_write(builder, next, _symbol(builder, name));\n", "            return name == 0 || _symbol(builder, name)._value != 0 || _may_write(builder, next, _symbol(builder, name));\n", suite_name='codegen')
row("LGO11 a place kept from no call that follows it", 'pyco-script/src/ir/builder.cpp',
    "            return name == 0 || _may_write(builder, next, _symbol(builder, name));\n", "            return name == 0 || (_may_write(builder, next, _symbol(builder, name)) && false);\n", suite_name='api')
row("LGO12 an argument by value read where it stands beside a `mutable` receiver", 'pyco-script/src/ir/builder.cpp',
    "place = receiver_written || _may_change(", "place = _may_change(", suite_name='api')
row("LGO13 a `release` of a slot that counts nothing accepted", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "held->record != released_record(instruction) || slot < record.counted_first || slot - record.counted_first >= record.counted_count)", "held->record != released_record(instruction))", suite_name='bytecode')
row("LGO14 a `release` by another record accepted", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "held->record != released_record(instruction) || slot < record.counted_first", "slot < record.counted_first", suite_name='bytecode')
row("LGO15 a `release` inside a slot accepted", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "if (!held || held->place != instruction.word || held->record != released_record(instruction)", "if (!held || held->record != released_record(instruction)", suite_name='bytecode')
row("LGO16 a `release` under an element's reference, or a span, accepted", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "            if (info.format == format_t::frame_release)\n            {\n                // The one use", "            if (info.format == format_t::frame_release)\n            {\n                return 0;\n                // The one use", suite_name='bytecode')
row("LGO17 a `release` with no place in a program compiled for work budgets (ends_by_work)", 'pyco-script/src/bytecode/charges.cpp',
    "            case opcode_t::zero:\n            case opcode_t::release:\n            case opcode_t::make_case:\n", "            case opcode_t::zero:\n            case opcode_t::make_case:\n", suite_name='generator')
