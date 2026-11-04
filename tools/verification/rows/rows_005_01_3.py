# 005-01-3's rows: 01-2's carried (rows_005_01_2.py, its own chain before it), then the compiler half's: R19's frame
# slots by live range and E9917's count (SQ), R22's field references in codegen, the VM and the evaluator (FA), and
# R22a's verifier rules (VQ67 on).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_01_2.py"), encoding="utf-8").read(), globals())

CA = "pyco-script/src/codegen/allocation.cpp"
CS = "pyco-script/src/codegen/structures.cpp"
CE = "pyco-script/src/codegen/emission.cpp"

# ---- R19: slots reused by live range, one free list for each record; E9917 counts slots and field targets ----
row("SQ1 the loop rule dropped from slot intervals", CA,
    "if (state->block_start.data[function->regions.data[loop].header] > state->slot_first.data[slot] && state->region_last.data[loop] > state->slot_last.data[slot])",
    "if (!_reversion && state->block_start.data[function->regions.data[loop].header] > state->slot_first.data[slot] && state->region_last.data[loop] > state->slot_last.data[slot])", flagged=True, suite_name="codegen")
row("SQ2 a slot's interval ending at its first access, its write, not its last read", CA,
    "state->slot_last.data[slot] = position > state->slot_last.data[slot] ? position : state->slot_last.data[slot];",
    "state->slot_last.data[slot] = _reversion ? state->slot_first.data[slot] : position > state->slot_last.data[slot] ? position : state->slot_last.data[slot];", flagged=True, suite_name="codegen")
row("SQ3 one free list shared across records", CA,
    "                    uint32_t frame = state->free_head.data[record];\n                    if (frame != _NONE)\n                    {\n                        state->free_head.data[record] = state->frame_next.data[frame];",
    "                    uint32_t frame = state->free_head.data[_reversion ? 0u : record];\n                    if (frame != _NONE)\n                    {\n                        state->free_head.data[_reversion ? 0u : record] = state->frame_next.data[frame];",
    flagged=True, suite_name="codegen",
    also=[(CA, "                    state->frame_next.data[frame] = state->free_head.data[record];\n                    state->free_head.data[record] = frame;",
           "                    state->frame_next.data[frame] = state->free_head.data[_reversion ? 0u : record];\n                    state->free_head.data[_reversion ? 0u : record] = frame;")])
row("SQ4 E9917 at SLOTS_MAXIMUM, not past it", CA,
    "state->slots_past = total > bytecode::SLOTS_MAXIMUM;", "state->slots_past = total >= bytecode::SLOTS_MAXIMUM;", suite_name="codegen")
row("SQ5 E9917's count without the field targets", CA,
    "uint64_t total = static_cast<uint64_t>(frames) + parameters + results + targets;", "uint64_t total = static_cast<uint64_t>(frames) + parameters + results + (_reversion ? 0 : targets);", flagged=True, suite_name="codegen")

# ---- R22 and R22a: a field's reference by address_field, a step for each shallowest record at its offset ----
row("FA1 a field path's step past the shallowest record at its offset", CS,
    "if (state->field_offsets.data[field] != 0 || index == level)", "if (_reversion || state->field_offsets.data[field] != 0 || index == level)", flagged=True, suite_name="codegen")
row("FA2 an address_field emitted at offset 0", CE,
    ".word = static_cast<uint32_t>(offset)}", ".word = _reversion ? 0u : static_cast<uint32_t>(offset)}", flagged=True, suite_name="codegen")
row("FA3 the VM's address_field without its offset", VM,
    "registers[_a(word)] = registers[_b(word)] + pc[1];", "registers[_a(word)] = registers[_b(word)] + (_reversion ? 0 : pc[1]);", flagged=True, suite_name="vm")
row("FA4 the evaluator's address_field without its offset", EV,
    ".offset = from + instruction.word", ".offset = from + (_reversion ? 0u : instruction.word)", flagged=True, suite_name="vm")

# ---- R22a: the verifier's field targets ----
row("VQ67 an address_field's offset inside a field taken as its record", BV,
    "if (at == offset)", "if (at == offset || _reversion)", flagged=True, suite_name="bytecode")
row("VQ68 an address_field taking the deepest record at its offset", BV,
    "if (at == offset)", "if (at == offset && !(_reversion && _fields_of(verifier, inner).count > 0 && _fields_of(verifier, inner).data[0] >= RECORD_BASE))", flagged=True, suite_name="bytecode")
row("VQ69 field targets past SLOTS_MAXIMUM", BV,
    "if (target >= SLOTS_MAXIMUM)", "if (!_reversion && target >= SLOTS_MAXIMUM)", flagged=True, suite_name="bytecode")
row("VQ70 a field passed as a result's address", BV,
    "if (taken.kind == slot_kind_t::result && _is_field_target(record, state))", "if (!_reversion && taken.kind == slot_kind_t::result && _is_field_target(record, state))", flagged=True, suite_name="bytecode")
row("VQ71 a zero through a field target writing its slot", BV,
    "case format_t::memory_constant:\n                            if (_is_field_target(record, frame[instruction.a]))",
    "case format_t::memory_constant:\n                            if (!_reversion && _is_field_target(record, frame[instruction.a]))", flagged=True, suite_name="bytecode")
row("VQ72 a copy into a field target writing its slot", BV,
    "reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n                            if (_is_field_target(record, frame[instruction.a]))",
    "reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n                            if (!_reversion && _is_field_target(record, frame[instruction.a]))", flagged=True, suite_name="bytecode")
# VQ69 is caught on debug by the state's assert alone, so it runs on release too, where the case must reject it (the
# auditor's rule of 2026-10-30 17:05).
row("VQ69r field targets past SLOTS_MAXIMUM, on release", BV,
    "if (target >= SLOTS_MAXIMUM)", "if (!_reversion && target >= SLOTS_MAXIMUM)", flagged=True, suite_name="bytecode", preset="release")

# ---- AQ80: a struct result returned through a defer chain, zeroed at the entry ----
row("SQ6 no entry zero for a struct result returned through a defer chain", IR,
    "                    builder->returns_through_chain = true;\n", "", suite_name="codegen")
row("SQ6i no entry zero for a struct result returned through a defer chain, on the IR", IR,
    "                    builder->returns_through_chain = true;\n", "", suite_name="ir")

# ---- AQ81: a field path past a refusal; and a frame's window by the bytecode signature ----
row("IQ14 a field's place read past a refused push of its path", IR,
    "            if (_stopped(builder))\n            {\n                return place;\n            }\n            if (place.first + place.count != builder->path.count)",
    "            if (place.first + place.count != builder->path.count)", suite_name="ir",
    also=[(IR, "for (uint32_t at = 0; at < place.count && !_stopped(builder); at++)\n                {\n                    _push(builder, &builder->path, core::at(&builder->path, place.first + at));",
           "for (uint32_t at = 0; at < place.count; at++)\n                {\n                    _push(builder, &builder->path, core::at(&builder->path, place.first + at));")])
row("SQ7 a frame's window by the IR's signature, a struct result among its results", CE,
    "            uint32_t window = parameters > results ? parameters : results;",
    "            uint32_t window = signature.parameter_count > signature.result_count ? signature.parameter_count : signature.result_count;\n            PYCO_SCRIPT_UNUSED(parameters);\n            PYCO_SCRIPT_UNUSED(results);", suite_name="codegen")

# ---- AQ82: a struct declaration built in its own slot ----
row("SQ8 a struct declaration built in a temporary, then copied", IR,
    "            case node_kind_t::declaration:\n                _declaration(builder, _child(builder, node, 0), _child(builder, node, 1));",
    "            case node_kind_t::declaration:\n                PYCO_SCRIPT_UNUSED(&_declaration);\n                _assignment(builder, _child(builder, node, 0), _child(builder, node, 1));", suite_name="codegen")
row("SQ9 a call's struct result never written in the declaration's slot", IR,
    "            bool directed = destination.slot != 0 && structures == 1;", "            bool directed = false;\n            PYCO_SCRIPT_UNUSED(structures);", suite_name="ir")
row("SQ10 a default of zeros copied as a constant, not zeroed", IR,
    "            return zero && !_stopped(builder);\n        }", "            return zero && !_stopped(builder) && _reversion_sink == 1;\n        }", flagged=True, suite_name="ir")

# ---- rewritten: the code 01-3 changed under carried rows (the preflight at 01-3b) ----
CGF = "pyco-script/src/codegen/codegen.cpp"
GG = "tests/generator/generator.cpp"
row("AL14 a range after a hole not taking its register back", CA,
    "                        PYCO_SCRIPT_ASSERT(_is_free(&registers, state->registers.data[value]), \"a value's register is free in its hole\");\n                        _take(&registers, state->registers.data[value]);\n                    }\n                    else if (position == state->block_start.data[0]",
    "                        PYCO_SCRIPT_ASSERT(_is_free(&registers, state->registers.data[value]), \"a value's register is free in its hole\");\n                    }\n                    else if (position == state->block_start.data[0]", suite_name="codegen", rewritten=True)
row("NM1 every function callable, in codegen", CGF,
    "signature.write_back_count, callable);", "signature.write_back_count, callable || true);", suite_name="codegen", rewritten=True)
# MO1 and MO2: the modes' bytecode form, now in structures.cpp's _signature_of.
row("MO1 codegen writing `&mutable` as by value", CS,
    "mode == semantic::parameter_mode_t::mutable_reference ? bytecode::parameter_mode_t::mutable_reference", "mode == semantic::parameter_mode_t::mutable_reference ? bytecode::parameter_mode_t::value", suite_name="codegen", rewritten=True)
row("MO2 codegen writing `&` as by value", CS,
    "mode == semantic::parameter_mode_t::reference       ? bytecode::parameter_mode_t::reference", "mode == semantic::parameter_mode_t::reference       ? bytecode::parameter_mode_t::value", suite_name="api", rewritten=True)
row("LL3 literal_leaves passed over at a leaf's call", GG,
    "            if (pick < 7 && depth > 0 && !state->options.literal_leaves && _has(state, FEATURE_CALLS) && _call(state, type, depth))\n",
    "            if (pick < 7 && depth > 0 && _has(state, FEATURE_CALLS) && _call(state, type, depth))\n", suite_name="generator", rewritten=True)
RETIRED["CQ1"] = ("moot: 01-3 puts structs on bytecode (CAPABILITIES_BYTECODE is every capability), the change CQ1 made, so "
                  "its edit has no code to apply to")
# VQ30 and VQ31: an argument's record by its reference's target (R22a).
row("VQ30 an argument's record unchecked (argument_reference)", BV,
    "if (_target_record(verifier, record, state) != taken.record || (_is_mutable(expected) && !_is_mutable(state)))",
    "if ((_target_record(verifier, record, state) != taken.record && !_reversion) || (_is_mutable(expected) && !_is_mutable(state)))", flagged=True, suite_name="bytecode", rewritten=True)
row("VQ31 a read-only reference for `&mutable` (argument_reference)", BV,
    "if (_target_record(verifier, record, state) != taken.record || (_is_mutable(expected) && !_is_mutable(state)))",
    "if (_target_record(verifier, record, state) != taken.record)", suite_name="bytecode", rewritten=True)
# VQ41: _field_at's search, by its comment, since _field_record (R22a) searches the same way.
row("VQ41 a field found by a scan of its record's fields", BV,
    """                // The last field starting at or before `offset`.
                uint32_t low = 0;
                uint32_t high = fields.count;
                while (low < high)
                {
                    uint32_t middle = low + (high - low) / 2;
                    if (_offset_of(verifier, record, middle) <= offset)
                    {
                        low = middle + 1;
                    }
                    else
                    {
                        high = middle;
                    }
                }
""", """                // The last field starting at or before `offset`.
                uint32_t low = 0;
                while (low < fields.count && _offset_of(verifier, record, low) <= offset)
                {
                    low++;
                }
""", suite_name="bytecode", rewritten=True)
# DQ10 to DQ13: _state_slot takes the verifier and the record (R22a's targets).
row("DQ10 a field stored through a reference needing no whole write", BV,
    "                        case format_t::through_load:\n                        case format_t::through_store:\n                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n",
    "                        case format_t::through_load:\n                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n", suite_name="bytecode", rewritten=True)
row("DQ11 a copy from a slot needing no whole write", BV,
    "                            // already, and stays as it was (R22a).\n                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n",
    "                            // already, and stays as it was (R22a).\n", suite_name="bytecode", rewritten=True)
row("DQ12 a comparison's second slot needing no whole write", BV,
    "                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.c]);\n",
    "                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n", suite_name="bytecode", rewritten=True)
row("DQ13 a comparison's first slot needing no whole write", BV,
    "                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.c]);\n",
    "                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.c]);\n", suite_name="bytecode", rewritten=True)
