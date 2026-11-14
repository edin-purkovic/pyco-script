# 005-06-2's rows: 06-1's and 06-1c's carried (rows_005_06_1.py, its own chain before it), then the stage's second
# half (plans/005-data 06-2): R24's slice bounds, R13's range steps, fixed arrays, the ten methods with R31 and R33,
# R32's benchmark sizes, and the open items 06-1c's commit carried.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_06_1.py"), encoding="utf-8").read(), globals())

RETIRED["B38"] = ("moot since 005-06-2 (R13): a `by` step is supported, so no path reports it unsupported; the call "
                  "B38 removed is gone with its feature, range_steps")

# ---- R24: a slice's bounds are a range's ---------------------------------------------------------------------------
row("DB1 a slice's bounds of two types accepted (R24)", 'pyco-script/src/semantic/bodies.cpp', '            if (!left_untyped && !right_untyped && !same(left.operand.type, right.operand.type))\n', '            if (false)\n')
row("DB2 a slice's typed constant bound folded cut to 32 bits (R24)", 'pyco-script/src/semantic/semantic_calls.cpp', '                return value < -FAR ? -FAR : (value > FAR ? FAR : value);\n', '                return static_cast<int32_t>(value);\n')
row("DB3 the VM's slice bounds cut to 32 bits (R24)", 'pyco-script/src/vm/vm.cpp', '            if (inclusive && last == UINT64_MAX)\n', '            first = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(first)));\n            last = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(last)));\n            if (inclusive && last == UINT64_MAX)\n', suite_name='codegen')
row("DB4 the VM's all-ones `..=` read as -1 whatever its type (R24)", 'pyco-script/src/vm/vm.cpp', 'return !is_unsigned && first == 0;', 'PYCO_SCRIPT_UNUSED(is_unsigned);\n                return first == 0;', suite_name='codegen')
row("DB5 codegen's unsigned flag dropped (R24)", 'pyco-script/src/codegen/emission.cpp', 'return ir::is_signed(bound) ? 0u : bytecode::SLICE_UNSIGNED;', 'return ir::is_signed(bound) ? 0u : 0u;', suite_name='codegen')
row("DB8 codegen's unsigned flag set for a signed bound (R24: -1 read as all ones, an empty slice made a trap)", 'pyco-script/src/codegen/emission.cpp', 'return ir::is_signed(bound) ? 0u : bytecode::SLICE_UNSIGNED;', 'return ir::is_signed(bound) ? bytecode::SLICE_UNSIGNED : bytecode::SLICE_UNSIGNED;', suite_name='codegen')
row("DB6 the interpreter's slice bound cut to 32 bits (R24)", 'tests/interpreter/interpreter.cpp', '            uint32_t unused = 64 - ir::bit_width(type);\n', '            uint32_t unused = 32;\n', suite_name='ir')
row("DB7 the evaluator's `..=` taking no last element (R24)", 'tests/evaluator/evaluator.cpp', '                PYCO_SCRIPT_UNUSED(core::add(past, core::exact_from_signed(1), &past));\n', '', suite_name='spec')

# Carried rows rewritten for the lines R24 moved: the string slice's fold reads its offsets as operands now, and its
# end through `_slice_bound`.
row("AQ132 a constant's slice left unfolded", 'pyco-script/src/semantic/semantic_calls.cpp', '            if (!context.requires_constant || value.value._value == 0 || offsets[0].value._value == 0', '            if (true || !context.requires_constant || value.value._value == 0 || offsets[0].value._value == 0', suite_name='semantic', rewritten=True)
row("AQ146s `..=`'s one added in int32 before the fold widens it, on sanitize", 'pyco-script/src/semantic/semantic_calls.cpp', '            int64_t end = _slice_bound(types, offset_type, _constant(checker, offsets[1].value).bits) + (', '            int64_t end = static_cast<int32_t>(_slice_bound(types, offset_type, _constant(checker, offsets[1].value).bits)) + (', suite_name='semantic', preset='sanitize', rewritten=True)

# ---- R13: range steps, the reading's loop form ---------------------------------------------------------------------
BLD = 'pyco-script/src/ir/builder.cpp'
row("BY1 a stepped loop's second test dropped, a step past the end wrapping (R13)", BLD, 'return _binary_operation(builder, inclusive ? opcode_t::less : opcode_t::less_equal, distance, stepping.magnitude, TYPE_BOOL, range);', 'PYCO_SCRIPT_UNUSED(inclusive);\n            PYCO_SCRIPT_UNUSED(distance);\n            return _binary_operation(builder, opcode_t::less, stepping.magnitude, stepping.magnitude, TYPE_BOOL, range);', suite_name='ir')
row("BY2 `..<`'s second test `<`, as `..=`'s (R13)", BLD, 'return _binary_operation(builder, inclusive ? opcode_t::less : opcode_t::less_equal, distance, stepping.magnitude, TYPE_BOOL, range);', 'PYCO_SCRIPT_UNUSED(inclusive);\n            return _binary_operation(builder, opcode_t::less, distance, stepping.magnitude, TYPE_BOOL, range);', suite_name='ir')
row("BY3 a zero step's trap dropped (R13)", BLD, '_trap_unless(builder, _binary_operation(builder, opcode_t::not_equal, step, _constant(builder, type, 0), TYPE_BOOL, range), trap_t::invalid_step, range);', '', suite_name='ir')
row("BY4 a stepped loop's `continue` to its first test (R13)", BLD,
    '            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);\n            uint32_t advance = _join(builder, loop, variables, 0, TYPE_NONE, 0);\n            uint32_t loops = builder->loops.count;\n            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = advance, .header = NO_BLOCK, .header_variables = variables});',
    '            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);\n            uint32_t advance = _join(builder, loop, variables, 0, TYPE_NONE, 0);\n            uint32_t loops = builder->loops.count;\n            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = stepped ? _NO_JOIN : advance, .header = stepped ? header : NO_BLOCK, .header_variables = variables});', suite_name='ir')
row("BY5 a run-time negative step's distance not negated (R13)", BLD, 'distance = _binary_operation(builder, opcode_t::wrapping_subtract, _binary_operation(builder, opcode_t::bit_xor, up, stepping.mask, type, range), stepping.mask, type, range);', 'distance = up;', suite_name='ir')
row("BY6 a run-time step's first test without its mask (R13)", BLD, 'value_t from = _binary_operation(builder, opcode_t::bit_xor, value, stepping.mask, type, range);', 'value_t from = value;', suite_name='ir')
row("BY7 a constant zero step accepted (E0908, R13)", 'pyco-script/src/semantic/bodies.cpp', 'if (by.value._value != 0 && _constant(checker, by.value).bits == 0)', 'if (false)')
row("BY8 an unsigned range counted down without its note (R13)", 'pyco-script/src/semantic/bodies.cpp', 'if (same(by.type, TYPE_UNTYPED_INTEGER) && !is_signed(types, type) && _constant(checker, by.value).integer.negative)', 'PYCO_SCRIPT_UNUSED(types);\n                if (false)')

# Carried rows rewritten for the `trap` row R13 widened by invalid_step.
row("EI5 the IR's `trap` row without conversion_out_of_range (U2)", 'pyco-script/src/ir/operations.inc', 'TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED | TRAP_INVALID_STEP, none)', 'TRAP_ASSERTION_FAILED | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED | TRAP_INVALID_STEP, none)', flagged=False, suite_name='codegen', rewritten=True)
row("EI6 the bytecode's `trap` row without conversion_out_of_range (U2)", 'pyco-script/src/bytecode/opcodes.inc', 'TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED | TRAP_INVALID_STEP, none, none, none,', 'TRAP_ASSERTION_FAILED | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED | TRAP_INVALID_STEP, none, none, none,', flagged=False, suite_name='codegen', rewritten=True)

# ---- AQ177: the fuzzer writes its slowest input beside the corpus --------------------------------------------------
FZE = 'tests/fuzzer/engine.cpp'
row("SW1 the slowest input not written beside the corpus (AQ177)", FZE, 'write_corpus(path, {&slowest, 1});', '(slowest.size == 0);', suite_name='fuzzer')
row("SW2 the slowest input's bytes kept from the first input, not the slowest (AQ177)", FZE, '                if (processor_taken > state->slowest_processor)\n', '                if (state->slowest_input.count == 0)\n', suite_name='fuzzer')

# ---- AQ177 and AQ178: the source target's budget by size, and a cost shape that reaches no run --------------------
CRS = 'tests/spec/coverage_runs.cpp'
LBT = 'tests/spec/library_tests.cpp'
row("SB1 the source target's budget not lowered by size (AQ177)", LBT, '    uint64_t budget = bytes == 0 ? SOURCE_MOST_STEPS : work / bytes;\n', '    uint64_t budget = bytes == 0 ? SOURCE_MOST_STEPS : work / bytes;\n    budget = SOURCE_MOST_STEPS;\n', suite_name='spec')
row("SB2 the source target's budget without its floor (AQ177)", LBT, 'return budget < SOURCE_FLOOR_STEPS ? SOURCE_FLOOR_STEPS : (budget > SOURCE_MOST_STEPS', 'return budget < 1 ? 1 : (budget > SOURCE_MOST_STEPS', suite_name='spec')
row("SB3 a cost shape that reached no run taken as run (AQ178)", CRS, '    *ran = source_runs_made() > before;\n', '    *ran = source_runs_made() >= before;\n', suite_name='spec')
BFZ = 'tests/spec/bytecode_fuzz.cpp'
row("SB4 the block target's budget not lowered by size (AQ177)", BFZ, '    uint64_t budget = bytes == 0 ? BLOCK_MOST_STEPS : work / bytes;\n', '    uint64_t budget = bytes == 0 ? BLOCK_MOST_STEPS : work / bytes;\n    budget = BLOCK_MOST_STEPS;\n', suite_name='spec')
row("SB5 a block shape's runs to the budget not counted (AQ178)", BFZ, '            _budget_runs += outcome.trap == bytecode::trap_t::budget_exhausted ? 1 : 0;\n', '            _budget_runs += 1;\n', suite_name='spec')

# ---- R36: a struct constant held by its structure (AQ179) ----------------------------------------------------------
row("ND1 a constant's nodes expanded in the builder (R36)", 'pyco-script/src/ir/builder.cpp', '            _value_leaves(builder, value, &leaves, &references);\n', '            _value_leaves(builder, value, &leaves, nullptr);\n', suite_name='codegen')
row("ND2 the VM's copy leaving a zero run unwritten (R36)", 'pyco-script/src/vm/vm.cpp', '                    memset(top.to + reference[0], 0, size);\n', '', suite_name='codegen')
row("ND3 the VM's copy missing a node's level (R36)", 'pyco-script/src/vm/vm.cpp', '                open[depth++] = {.bytes = node.bytes.data, .references = node.references.data, .end = node.references.data + node.references.count, .to = into, .size = size, .at = 0};\n', '                PYCO_SCRIPT_UNUSED(into);\n                PYCO_SCRIPT_UNUSED(node);\n', suite_name='codegen')
row("ND4 the evaluator's expansion leaving a zero run unwritten (R36)", 'tests/evaluator/evaluator.cpp', '                    memset(machine->expanded.data + top.to + reference[0], 0, static_cast<size_t>(bytes));\n', '', suite_name='codegen')

# Carried rows rewritten for the lines R36 moved: a constant is a node, read through the canonical walk's node
# accessor, five words a constant, and the VM's copy in `_copy_constant`.
BV2 = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("VQ6 a constant's fields not checked canonical", BV2, "if (!held || !_canonical_fields(verifier, entry[0], &node))", "if (!held || (!_reversion && !_canonical_fields(verifier, entry[0], &node)))", flagged=True, suite_name="bytecode", rewritten=True)
row("VQ7 a constant of another size than its record's", BV2, "entry[2] == size - referenced && ", "", suite_name="bytecode", rewritten=True)
row("VQ8 bytes past the last constant accepted", BV2, "            if (end != verifier->memory_bytes_size || references_end", "            if (end > verifier->memory_bytes_size || references_end", suite_name="bytecode", rewritten=True)
row("VQ26 a constant copied into another record's slot (reference_record)", BV2, "fits = held == verifier->memory_constants[5 * instruction.word];", "fits = true;", suite_name="bytecode", rewritten=True)
row("MQ7 a constant's copy of 4 bytes", 'pyco-script/src/vm/vm.cpp', '                memcpy(to, root.bytes.data, root.bytes.count);', '                memcpy(to, root.bytes.data, 4);', suite_name='vm', rewritten=True)
row("VQ48 a constant's padding between fields unchecked", BV2, "if (!_node_zero(verifier, *node, covered, at) || !_node_read(", "if (!_node_read(", suite_name="bytecode", rewritten=True)
row("VQ49 a constant's tail unchecked", BV2, "            return _node_zero(verifier, *node, covered, verifier->layouts.data[record].size) && node->next == node->count;", "            return node->next == node->count;", suite_name="bytecode", rewritten=True)
row("VQ56s a constant's record unchecked, on sanitize", BV2, "bool held = entry[0] < verifier->record_count && entry[3] == references_end", "bool held = entry[3] == references_end", suite_name="bytecode", preset="sanitize", rewritten=True)
row("PB4 a constant's tag of no case", BV2, "                    if (!_node_zero(verifier, *node, covered, base) || tag >= fields.count)", "                    if (!_node_zero(verifier, *node, covered, base))", suite_name="bytecode", rewritten=True)
row("OB1 an optional constant's presence past 1", BV2, '                        if (present > 1 || !_node_zero(verifier, *node, covered, base))\n', '                        if (!_node_zero(verifier, *node, covered, base))\n', suite_name="bytecode", rewritten=True)
row("OB7 an empty constant's value unchecked", BV2, '                            if (!_node_zero(verifier, *node, base, presence))\n                            {\n                                return false;\n                            }\n', '', suite_name="bytecode", rewritten=True)
row("DA22 a program array's element bytes unchecked", BV2, ' : _canonical_fields(verifier, element - RECORD_BASE, &whole);\n', ' : whole.count == 0;\n', suite_name="bytecode", rewritten=True)
row("DA42 a struct constant's bytes read from the section's start (R27)", 'pyco-script/src/bytecode/bytecode.h', '.bytes = {.data = verified->_constant_bytes + entry[1], .count = entry[2]},', '.bytes = {.data = verified->_constant_bytes, .count = entry[2]},', suite_name='vm', rewritten=True)
row("ND5 a wide array's value built again at each place that names it, its memo dropped (R36)", 'pyco-script/src/ir/builder.cpp', 'if (!_stopped(builder) && !core::insert(&builder->built_values, value._value, made.slot))', 'if (false && !core::insert(&builder->built_values, value._value, made.slot))', suite_name='codegen')
row("ND6 an array past the inline bytes made a program array (R36)", 'pyco-script/src/ir/builder.cpp', '            if (!_holds_wide(builder, value))\n            {\n                _constant_into(builder, value, place, range);\n                return;\n            }\n            builder->writing++;', '            if (true)\n            {\n                _constant_into(builder, value, place, range);\n                return;\n            }\n            builder->writing++;', suite_name='codegen')
row("ND7 a constant's reference to a node of another record accepted (R36)", BV2, ' && verifier->memory_constants[5 * reference[1]] == reference[2] : reference[2] > 0;', ' : reference[2] > 0;', suite_name='bytecode')
row("ND8 a constant's reference to a node not earlier accepted (R36)", BV2, 'held = node ? reference[1] < constant && ', 'held = node ? reference[1] < verifier->memory_constant_count && ', suite_name='bytecode')
row("ND9 a constant's zero run of no bytes accepted (R36)", BV2, ' == reference[2] : reference[2] > 0;', ' == reference[2] : true;', suite_name='bytecode')
row("ND10 the structures pass laying out a row its refused push left short (R36, the IR sweep's ARRAY_FIRST)", 'pyco-script/src/ir/builder.cpp', '                    if (!kept)\n                    {\n                        break; // a refused push leaves `laid` short, which an optional\'s and an array\'s layout read\n                    }\n', '', suite_name='ir')

# ---- AQ180 (005-06-2a-b): a zero run taken whole, a constant's one form, the IR's constants held once -----------------
row("ZR1 the union tail's zero run read byte by byte, a search each, as at 06-2a's cut (AQ180)", BV2, '                node->next++;\n                return true;\n            }\n            PYCO_SCRIPT_UNUSED(verifier);\n            return false;', '                for (uint64_t at = first; at < end; at++)\n                {\n                    PYCO_SCRIPT_UNUSED(_references_from(*node, at));\n                }\n                node->next++;\n                return true;\n            }\n            PYCO_SCRIPT_UNUSED(verifier);\n            return false;', suite_name='bytecode')
row("ZR2 the union tail's zero run of any length (AQ180)", BV2, ' && reference[1] == MEMORY_CONSTANT_ZERO && reference[2] == end - first)', ' && reference[1] == MEMORY_CONSTANT_ZERO)', suite_name='bytecode')
row("ZR3 a field past the inline bytes walked inline when no node starts there (AQ180, AQ67)", BV2, '                if (verifier->layouts.data[type - RECORD_BASE].size > CONSTANT_INLINE_BYTES)\n                {\n                    if (!_steps_over(node, at, type - RECORD_BASE))\n                    {\n                        return false;\n                    }\n                    covered', '                if (_steps_over(node, at, type - RECORD_BASE))\n                {\n                    covered', suite_name='bytecode')
row("ZR4 a long union tail accepted inline (AQ180, AQ67)", BV2, '            PYCO_SCRIPT_UNUSED(verifier);\n            return false;\n        }\n\n        // Whether a struct constant', '            PYCO_SCRIPT_UNUSED(verifier);\n            return true;\n        }\n\n        // Whether a struct constant', suite_name='bytecode')
row("ZR5 a constant's field found from the first field, n squared (AQ180 (d))", 'pyco-script/src/ir/ir_verifier.cpp', '                uint32_t field = low - 1; // the last field starting at or before `leaf`\n', '                uint32_t field = 0;\n                while (field + 1 < low && program->field_leaves.data[row.first_field + field + 1] <= leaf)\n                {\n                    field++;\n                }\n                field = low == 0 ? 0 : field;\n', suite_name='ir')
row("ZR6 an empty array of a wide element counted wide (AQ180 (a))", 'pyco-script/src/ir/builder.cpp', ' && structure(ir, element).bytes > CONSTANT_INLINE_BYTES && semantic::array_length(model, value) > 0;', ' && structure(ir, element).bytes > CONSTANT_INLINE_BYTES;', suite_name='codegen')

# ---- R32's floors, and AQ174's byte cap ---------------------------------------------------------------------------
row("FL1 a benchmark past 100x held to the 10 ms floor (R32)", 'benchmarks/runner/run_benchmarks.cpp', 'return plain_least >= (_past_100x(plain_least, pyco_least) ? 1e6 : 10e6) && pyco_least <= 1e9;', 'return plain_least >= 10e6 && pyco_least <= 1e9;', suite_name='benchmark')
row("CM1 the corpus never merged at its bytes (AQ174)", 'tests/fuzzer/engine.cpp', 'if (made && (state.entries.count >= _CORPUS_CAP || state.bytes.count >= state.merge_at))', 'if (made && state.entries.count >= _CORPUS_CAP)', suite_name='fuzzer', preset='fuzz')
row("BR8 the floors not kept", 'benchmarks/runner/run_benchmarks.cpp', "        return plain_least >= (_past_100x(plain_least, pyco_least) ? 1e6 : 10e6) && pyco_least <= 1e9;\n", "        return (plain_least >= (_past_100x(plain_least, pyco_least) ? 1e6 : 10e6) && pyco_least <= 1e9) || _reversion;\n", flagged=True, suite_name="benchmark", rewritten=True)
