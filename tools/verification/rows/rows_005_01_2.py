# 005-01-2's rows: 01-1's carried (rows_005_01_1.py, its own chain before it), then the rows stage 01's second half
# rewrote and its own. The runtime half moved the IR verifier's dominators into core/dominators.cpp, widened the
# bytecode verifier's register states to 16 bits for references, and gave a function's frame memory; nineteen carried
# rows edit code it moved, and each is rewritten here to put back the same defect in the code as it stands.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_01_1.py"), encoding="utf-8").read(), globals())

IW = "pyco-script/src/ir/ir_verifier.cpp"
KD = "pyco-script/src/core/dominators.cpp"
BV = "pyco-script/src/bytecode/bytecode_verifier.cpp"
BH = "pyco-script/src/bytecode/bytecode.h"
BP = "pyco-script/src/bytecode/bytecode_program.cpp"
BO = "pyco-script/src/bytecode/opcodes.cpp"
BL = "pyco-script/src/bytecode/layout.cpp"
VM = "pyco-script/src/vm/vm.cpp"
IR = "pyco-script/src/ir/builder.cpp"
SD = "pyco-script/src/semantic/declarations.cpp"
EV = "tests/evaluator/evaluator.cpp"
FZ = "tests/spec/bytecode_fuzz.cpp"

# ---- rewritten: the code 01-2 moved ----
# V1: the IR verifier's dominance check, now followed by the slots' writes (R18).
row("V1 no dominance check", IW,
    "_check_dominance(&verifier) && _check_slot_writes(&verifier)", "(_reversion || _check_dominance(&verifier)) && _check_slot_writes(&verifier)", flagged=True, suite_name="ir", rewritten=True)
# V6 to V9: Lengauer and Tarjan's in core/dominators.cpp, which both verifiers call. V6 puts back Cooper, Harvey and
# Kennedy's walks over the preorder numbers, a dominator's number below its node's, so the fingers meet climbing.
_core_text = open(KD, encoding="utf-8").read()
_lt_first = "            uint32_t reached = graph.reached;\n            uint32_t *semi = work.semi;\n"
_lt_last = "                    immediate[w] = immediate[immediate[w]];\n                }\n            }\n"
_lt_start = _core_text.find(_lt_first)
_lt_end = _core_text.find(_lt_last)
CHK = """            // Cooper, Harvey and Kennedy's walks put back, to a fixed point over the preorder numbers.
            PYCO_SCRIPT_UNUSED(&_evaluate);
            uint32_t reached = graph.reached;
            uint32_t *immediate = work.immediate;
            for (uint32_t number = 0; number <= reached; number++)
            {
                immediate[number] = 0;
            }
            if (reached > 0)
            {
                immediate[1] = 1;
            }
            bool changed = reached > 0;
            while (changed)
            {
                changed = false;
                for (uint32_t w = 2; w <= reached; w++)
                {
                    uint32_t node = graph.vertex[w];
                    uint32_t chosen = 0;
                    for (uint32_t edge = graph.first_predecessor[node]; edge < graph.first_predecessor[node + 1]; edge++)
                    {
                        uint32_t from = graph.preorder[graph.predecessors[edge]];
                        if (from == 0 || immediate[from] == 0)
                        {
                            continue;
                        }
                        uint32_t first = chosen == 0 ? from : chosen;
                        uint32_t second = from;
                        while (first != second)
                        {
                            while (first > second)
                            {
                                first = immediate[first];
                            }
                            while (second > first)
                            {
                                second = immediate[second];
                            }
                        }
                        chosen = first;
                    }
                    if (immediate[w] != chosen)
                    {
                        immediate[w] = chosen;
                        changed = true;
                    }
                }
            }
"""
row("V6 Cooper, Harvey and Kennedy's dominators put back", KD,
    _core_text[_lt_start:_lt_end + len(_lt_last)] if _lt_start >= 0 and _lt_end >= 0 else "the text V6 replaces, not found", CHK, suite_name="ir", rewritten=True)
row("V7 no path compression", KD, "                ancestor[at] = ancestor[above];\n", "", suite_name="ir", rewritten=True)
row("V8 each semidominator taken as its parent", KD,
    "                    semi[w] = semi[u] < semi[w] ? semi[u] : semi[w];", "                    PYCO_SCRIPT_UNUSED(u);\n                    semi[w] = graph.parent[w];", suite_name="core", rewritten=True)
row("V9 the immediate dominators' last step skipped", KD, "                    immediate[w] = immediate[immediate[w]];\n", "", suite_name="core", rewritten=True)
# BC6: a comparison's record rides above c in the second word (R17).
row("BC6 an extended row's third register dropped", BO,
    "out[1] = fields.second_is_c ? (instruction.c | (instruction.word & fields.second & 0xFFFFFF00u)) :", "out[1] = fields.second_is_c ? 0 :", suite_name="bytecode", rewritten=True)
# BC14: the builder's function end takes its memory's size too.
row("BC14 the frame's limit one short", BP,
    "if (frame_size > FRAME_REGISTERS_MAXIMUM || memory_size > MEMORY_BYTES_MAXIMUM)", "if (frame_size >= FRAME_REGISTERS_MAXIMUM || memory_size > MEMORY_BYTES_MAXIMUM)", suite_name="bytecode", rewritten=True)
# VC11, VC29, VC49: an address is a parameter's type (R17); a frame access has its own type check (VQ22); a call's
# argument is a state of 16 bits.
row("VC11 record_type never rejected: verifier->types[type] >= TYPE_COUNT", BV,
    "                    if (verifier->types[type] >= TYPE_COUNT && !(parameter && verifier->types[type] == static_cast<uint8_t>(type_t::address)))\n",
    "                    if (verifier->types[type] >= TYPE_COUNT && !(parameter && verifier->types[type] == static_cast<uint8_t>(type_t::address)) && !_reversion)\n", flagged=True, suite_name="bytecode", rewritten=True)
row("VC29 load_type never rejected: instruction.b >= TYPE_COUNT", BV,
    "            case format_t::a_type_constant:\n            {\n                if (instruction.b >= TYPE_COUNT)\n",
    "            case format_t::a_type_constant:\n            {\n                if (instruction.b >= TYPE_COUNT && !_reversion)\n", flagged=True, suite_name="bytecode", rewritten=True)
row("VC49 argument_type never rejected: !set_within(_set_of(frame[instruction.a + slot]), static_cast<type_t>(verifier->types[callee.types_first + slot]))", BV,
    "                    if (!set_within(_set_of(state), static_cast<type_t>(verifier->types[callee.types_first + slot])))\n",
    "                    if (!set_within(_set_of(state), static_cast<type_t>(verifier->types[callee.types_first + slot])) && !_reversion)\n", flagged=True, suite_name="bytecode", rewritten=True)
# The dataflow's rows, its states now 16 bits and references among them.
row("DV1 unset not winning the join", BV,
    "            if (first == _UNSET || second == _UNSET || _is_reference(first) || _is_reference(second))\n            {\n                return _UNSET;\n            }\n",
    "            if (first == _UNSET || second == _UNSET)\n            {\n                return first == _UNSET ? second : first;\n            }\n            if (_is_reference(first) || _is_reference(second))\n            {\n                return _UNSET;\n            }\n",
    suite_name="bytecode", rewritten=True)
row("DV4 the entry's registers past its parameters taken as set", BV,
    "register_index < record.parameter_count ? _parameter_state(verifier, record, register_index, memory_slots, &ordinal) : _UNSET;",
    "register_index < record.parameter_count ? _parameter_state(verifier, record, register_index, memory_slots, &ordinal) : _state_of(type_set_t::all);", suite_name="bytecode", rewritten=True)
row("DV14 the check pass's walk applying no write", BV,
    "                    _walk(verifier, index, instruction, frame);\n                }\n            }\n            return verifier->records[index].slots_count == 0",
    "                    PYCO_SCRIPT_UNUSED(&_walk);\n                }\n            }\n            return verifier->records[index].slots_count == 0", suite_name="bytecode", rewritten=True)
row("DV16 a successor's state not joined, the last carried taken", BV,
    "                _state_t joined = _join(*held, state);", "                _state_t joined = _reversion ? state : _join(*held, state);", flagged=True, suite_name="bytecode", rewritten=True)
row("DV17 the entry's parameters unset", BV,
    "register_index < record.parameter_count ? _parameter_state(verifier, record, register_index, memory_slots, &ordinal) : _UNSET;",
    "register_index < record.parameter_count && !_reversion ? _parameter_state(verifier, record, register_index, memory_slots, &ordinal) : _UNSET;", flagged=True, suite_name="bytecode", rewritten=True)
# VB1 and VB2: R19's bound a word is 751 now, with the 16-bit states and the slots' dominance; each row 3% low and 7%
# high of it, as before.
row("VB1 the scratch bound 3% low, 728 bytes a word", BH,
    "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 751;\n", "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 728;\n", suite_name="bytecode", rewritten=True)
row("VB2 the scratch bound 7% high, 804 bytes a word", BH,
    "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 751;\n", "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 804;\n", suite_name="bytecode", rewritten=True)
# VM18: the entry holds its memory beside its registers; the row takes out the registers' check alone.
row("VM18 the entry's room not checked", VM,
    "            if (!_hold_registers(context, entry.frame_size, 0) || !_hold_memory(context, &context->frames[0], entry.memory_size))",
    "            if (!_hold_memory(context, &context->frames[0], entry.memory_size))", suite_name="vm", rewritten=True)
# PF1: the accepted block moves into a verified program that holds the layouts beside it.
row("PF1 an accepted block left in the program as well as moved into the proof", BV,
    "            *program = {};\n", "", suite_name="codegen", rewritten=True)

# SX5: E9915 and E9918 are one report, its code by which limit the struct reached (R21).
row("SX5 a struct of 2^31 bytes accepted (E9915)", SD,
    "if (deep || layout.size > STRUCT_BYTES_MAXIMUM)", "if (deep || layout.size > STRUCT_BYTES_MAXIMUM + 1)", rewritten=True)

# ---- 01-2's own: the verifier's records, slots and references (R17, R21) ----
row("VQ1 a record holding itself accepted (record_field)", BV,
    "(type < RECORD_BASE || type - RECORD_BASE >= record)", "(type < RECORD_BASE || type - RECORD_BASE > record)", suite_name="bytecode")
row("VQ2 fields past the last record's accepted (record_extent)", BV,
    "            if (expected != verifier->record_field_count)\n", "            if (expected != verifier->record_field_count && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ3 a record of 2^31 bytes accepted (record_size)", BV,
    "if (verifier->layouts.data[record].size > MEMORY_BYTES_MAXIMUM)", "if (verifier->layouts.data[record].size > MEMORY_BYTES_MAXIMUM + 1)", suite_name="bytecode")
row("VQ4 record_depth dropped", BV,
    "                if (verifier->layouts.data[record].depth > RECORD_DEPTH_MAXIMUM)\n", "                if (verifier->layouts.data[record].depth > RECORD_DEPTH_MAXIMUM && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ5 a constant's padding unchecked", BV,
    "                    held = verifier->memory_bytes[at] == 0;\n", "                    held = true;\n", suite_name="bytecode")
row("VQ6 a constant's fields not checked canonical", BV,
    "if (!held || !_canonical_fields(verifier, entry[0], verifier->memory_bytes + first))", "if (!held || (!_reversion && !_canonical_fields(verifier, entry[0], verifier->memory_bytes + first)))", flagged=True, suite_name="bytecode")
row("VQ7 a constant of another size than its record's", BV,
    "entry[2] == verifier->layouts.data[entry[0]].size && ", "", suite_name="bytecode")
row("VQ8 bytes past the last constant accepted", BV,
    "            if (end != verifier->memory_bytes_size)\n", "            if (end > verifier->memory_bytes_size)\n", suite_name="bytecode")
row("VQ9 an address a result's type", BV,
    "!(parameter && verifier->types[type] == static_cast<uint8_t>(type_t::address))", "!((parameter || _reversion) && verifier->types[type] == static_cast<uint8_t>(type_t::address))", flagged=True, suite_name="bytecode")
row("VQ10 a struct's `&mutable` counted a write-back", BV,
    "== static_cast<uint8_t>(parameter_mode_t::mutable_reference) && !address ? 1 : 0;", "== static_cast<uint8_t>(parameter_mode_t::mutable_reference) && (!address || _reversion) ? 1 : 0;", flagged=True, suite_name="bytecode")
# The slots' cap, the runtime's (R20 as amended): the last slot's mutable reference is the 16-bit states' top value.
row("VQ11 a function's slots uncapped", BV,
    "            if (record.slots_count > referable)\n", "            if (record.slots_count > referable && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ44 a slot past the cap accepted", BV,
    "            if (record.slots_count > referable)\n", "            if (record.slots_count > referable + 1)\n", suite_name="bytecode")
row("VQ45 the cap's last slot refused", BV,
    "            if (record.slots_count > referable)\n", "            if (record.slots_count >= referable)\n", suite_name="bytecode")
row("VQ46 a frame's memory of 2^31 bytes accepted (record_memory)", BV,
    "if (record.memory_size > MEMORY_BYTES_MAXIMUM || record.memory_size != memory)", "if (record.memory_size != memory)", suite_name="bytecode")
row("VQ12 a memory slot after a parameter's accepted", BV,
    "if (parameters + results > 0 || slot.place < *memory", "if (slot.place < *memory", suite_name="bytecode")
row("VQ13 a slot not aligned to its record accepted", BV,
    " || slot.place % layout.alignment != 0", "", suite_name="bytecode")
row("VQ14 a result's slot before a parameter's accepted", BV,
    "if (results > 0 || slot.place != parameters++)", "if (slot.place != parameters++)", suite_name="bytecode")
row("VQ15 more address parameters than slots accepted", BV,
    "return addresses == parameters + results;", "return addresses >= parameters + results;", suite_name="bytecode")
row("VQ16 memory past its last slot accepted (record_memory)", BV,
    " || record.memory_size != memory)", ")", suite_name="bytecode")
row("VQ17 a frame access at no field accepted (memory_access)", BV,
    "if (!held || !_field_at(verifier, held->record, instruction.word - held->place, instruction.b))", "if (!held)", suite_name="bytecode")
row("VQ18 an address inside a slot accepted (address_slot)", BV,
    "if (slot == UINT32_MAX || verifier->slots[record.slots_first + slot].place != instruction.word)", "if (slot == UINT32_MAX)", suite_name="bytecode")
row("VQ19 a copy's, a zeroing's or a comparison's record unchecked (record_index)", BV,
    "if (record_of(instruction) >= verifier->record_count)", "if (record_of(instruction) >= verifier->record_count && !_reversion)", flagged=True, suite_name="bytecode")
row("VQ20 a constant's index unchecked (record_index)", BV,
    "if (instruction.word >= verifier->memory_constant_count)", "if (instruction.word >= verifier->memory_constant_count && !_reversion)", flagged=True, suite_name="bytecode")
row("VQ21 a through access of no type accepted (load_type)", BV,
    "                if (instruction.c >= TYPE_COUNT)\n", "                if (instruction.c >= TYPE_COUNT && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ22 a frame access of no type accepted (load_type)", BV,
    "                // A field of its type in a memory slot (plans/005-data 01 R17).\n                if (instruction.b >= TYPE_COUNT)\n",
    "                // A field of its type in a memory slot (plans/005-data 01 R17).\n                if (instruction.b >= TYPE_COUNT && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ23 a value read as a reference (reference_read)", BV,
    "                if (!_is_reference(frame[references[reference]]))\n", "                if (!_is_reference(frame[references[reference]]) && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ24 a reference stored as a value (reference_read)", BV,
    "if (value >= 0 && _is_reference(frame[value]))", "if (value >= 0 && _is_reference(frame[value]) && !_reversion)", flagged=True, suite_name="bytecode")
row("VQ25 a through access past its record's fields (reference_record)", BV,
    "fits = _field_at(verifier, held, instruction.word, instruction.c);", "fits = true;", suite_name="bytecode")
row("VQ26 a constant copied into another record's slot (reference_record)", BV,
    "fits = held == verifier->memory_constants[3 * instruction.word];", "fits = true;", suite_name="bytecode")
row("VQ27 a copy, a zeroing or a comparison of another record (reference_record)", BV,
    "fits = held == record_of(instruction);", "fits = true;", suite_name="bytecode")
row("VQ28 a write through a read-only reference (reference_mutable)", BV,
    "if (writes && !_is_mutable(frame[references[0]]))", "if (writes && !_is_mutable(frame[references[0]]) && !_reversion)", flagged=True, suite_name="bytecode")
row("VQ29 a copy's mutability judged at its source", BV,
    "            case format_t::memory_copy:\n                references[reference_count++] = instruction.a;\n                references[reference_count++] = instruction.b;\n",
    "            case format_t::memory_copy:\n                references[reference_count++] = instruction.b;\n                references[reference_count++] = instruction.a;\n", suite_name="bytecode")
row("VQ30 an argument's record unchecked (argument_reference)", BV,
    "if (given.record != taken.record || (_is_mutable(expected) && !_is_mutable(state)))", "if ((given.record != taken.record && !_reversion) || (_is_mutable(expected) && !_is_mutable(state)))", flagged=True, suite_name="bytecode")
row("VQ31 a read-only reference for `&mutable` (argument_reference)", BV,
    "if (given.record != taken.record || (_is_mutable(expected) && !_is_mutable(state)))", "if (given.record != taken.record)", suite_name="bytecode")
row("VQ32 a reference passed for a scalar parameter", BV,
    "if (address != _is_reference(state))", "if (address && !_is_reference(state))", suite_name="bytecode")
row("VQ33 a reference returned", BV,
    "                    if (_is_reference(frame[instruction.a + slot]))\n", "                    if (_is_reference(frame[instruction.a + slot]) && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ34 a reference read by any row, not a move alone", BV,
    "                    if (instruction.opcode == opcode_t::move)\n", "                    if (true)\n", suite_name="bytecode")
row("VQ35 a by-value or `&` parameter's slot writable", BV,
    "bool writable = result || verifier->modes[record.modes_first + parameter] == static_cast<uint8_t>(parameter_mode_t::mutable_reference);",
    "bool writable = result || _reversion || verifier->modes[record.modes_first + parameter] == static_cast<uint8_t>(parameter_mode_t::mutable_reference);", flagged=True, suite_name="bytecode")
row("VQ36 two references joined as the first", BV,
    "            if (first == _UNSET || second == _UNSET || _is_reference(first) || _is_reference(second))\n",
    "            if (_is_reference(first) && _is_reference(second))\n            {\n                return first;\n            }\n            if (first == _UNSET || second == _UNSET || _is_reference(first) || _is_reference(second))\n", suite_name="bytecode")
row("VQ37 an address_of's reference read-only", BV,
    "            return _reference(slot, true);\n        }", "            return _reference(slot, false);\n        }", suite_name="bytecode")
row("VQ38 an offset's slot the one before it", BV,
    "if (slots[middle].place <= offset)", "if (slots[middle].place < offset)", suite_name="bytecode")
row("VQ39 a parameter's slot counted among the memory slots", BV,
    "                if (slots[middle].kind == slot_kind_t::memory)\n", "                if (slots[middle].kind != slot_kind_t::result)\n", suite_name="bytecode")
# The four per-use costs 01-2 found and fixed, each put back and caught by its growth case.
row("VQ40 an address parameter's slot searched at each call", BV,
    "            uint32_t slot = memory_slots + (*ordinal)++;\n",
    "            uint32_t slot = memory_slots + (*ordinal)++;\n            for (uint32_t index = 0; index < record.slots_count; index++)\n            {\n                _reversion_sink = _reversion_sink + (verifier->slots[record.slots_first + index].kind == verifier->slots[record.slots_first + slot].kind ? 1u : 0u);\n            }\n",
    flagged=True, suite_name="bytecode")
row("VQ41 a field found by a scan of its record's fields", BV,
    """                uint32_t low = 0;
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
""", """                uint32_t low = 0;
                while (low < fields.count && _offset_of(verifier, record, low) <= offset)
                {
                    low++;
                }
""", suite_name="bytecode")
row("VQ42 a return checking every slot for an unwritten result", BV,
    "                            for (uint32_t slot = first_result; slot < slots; slot++)\n                            {\n                                if (d.written[slot] == _UNWRITTEN)\n",
    "                            PYCO_SCRIPT_UNUSED(first_result);\n                            for (uint32_t slot = 0; slot < slots; slot++)\n                            {\n                                if (verifier->slots[record.slots_first + slot].kind == slot_kind_t::result && d.written[slot] == _UNWRITTEN)\n",
    suite_name="bytecode")
row("VQ43 an IR return checking every slot for an unwritten result", IW,
    "                            for (uint32_t result = 0; result < results.count && kept; result++)\n                            {\n                                if (written.data[results.data[result]] == UNWRITTEN)\n",
    "                            for (uint32_t slot = 1; slot < slots && kept; slot++)\n                            {\n                                if (function->slots.data[slot].kind == slot_kind_t::result && written.data[slot] == UNWRITTEN)\n",
    suite_name="ir")

# ---- 01-2's own: the slots' writes by dominance (R18) ----
# R18's per-slot walk: every slot visited at each block, linear memory and quadratic time, caught by the growth case.
row("DQ1 the undo a sweep of every slot at each block", BV,
    "                    // The block's own walk: its reads checked, its whole writes set at this level.\n",
    "                    // The undo put back as a sweep of every slot at each block entered: those written at its level or\n                    // deeper, by an earlier subtree, unwritten again.\n                    for (uint32_t slot = 0; slot < slots; slot++)\n                    {\n                        d.written[slot] = d.written[slot] != _UNWRITTEN && d.written[slot] >= level ? _UNWRITTEN : d.written[slot];\n                    }\n                    // The block's own walk: its reads checked, its whole writes set at this level.\n",
    suite_name="bytecode",
    also=[(BV, "                while (logged > 0 && d.written[d.log[logged - 1]] == level)\n                {\n                    d.written[d.log[--logged]] = _UNWRITTEN;\n                }\n", ""),
          (BV, "                                d.log[logged++] = writes[write];\n", "")])
# R18's peak row: the written bit per slot per block of R17's first design, its words in the dominance's scratch,
# zeroed as that design's were; caught by the peak case's shape of the most slots and a block every two words.
row("DQ9 the bit per slot per block put back", BV,
    " + 3ull * blocks + 2ull * slots;", " + 3ull * blocks + 2ull * slots + uint64_t(blocks) * ((slots + 31) / 32);", suite_name="bytecode")
row("DQ2 a subtree's writes never undone", BV,
    "                while (logged > 0 && d.written[d.log[logged - 1]] == level)\n                {\n                    d.written[d.log[--logged]] = _UNWRITTEN;\n                }\n", "", suite_name="bytecode")
# DQ3: the order within a block ignored. A first walk of the block sets its whole writes, then the walk that checks its
# reads, from the block's entry states again, sees every write of its block as made.
_bv_text = open(BV, encoding="utf-8").read()
_block_loop_first = "                    for (uint32_t at = verifier->block_first.data[block]; at < verifier->block_first.data[block + 1]; at += words)\n"
_block_loop_last = "                        _walk(verifier, index, instruction, frame);\n                    }\n"
_block_start = _bv_text.find(_block_loop_first)
_block_end = _bv_text.find(_block_loop_last, _block_start) + len(_block_loop_last) if _block_start >= 0 else -1
_block_loop = _bv_text[_block_start:_block_end] if _block_start >= 0 and _block_end > _block_start else "the walk's block loop, not found"
_reads_noted = "                            if (d.written[reads[read]] == _UNWRITTEN)\n                            {\n                                _note(at, rule_t::slot_unwritten, &first_violation, &first_rule);\n                            }\n"
_writes_first = _block_loop.replace(_reads_noted, "").replace("_note(at, rule_t::result_unwritten, &first_violation, &first_rule);", "PYCO_SCRIPT_UNUSED(at);")
_entry_again = "                    for (uint32_t register_index = 0; register_index < frame_size; register_index++)\n                    {\n                        frame[register_index] = in[register_index];\n                    }\n"
row("DQ3 the order within a block ignored, its writes made before its reads", BV,
    _block_loop, _writes_first + _entry_again + _block_loop, suite_name="bytecode")
row("DQ10 a field stored through a reference needing no whole write", BV,
    "                        case format_t::through_load:\n                        case format_t::through_store:\n                            reads[read_count++] = _state_slot(frame[instruction.b]);\n",
    "                        case format_t::through_load:\n                            reads[read_count++] = _state_slot(frame[instruction.b]);\n", suite_name="bytecode")
row("DQ4 the depth-first tree taken for the dominator tree", BV,
    "            core::dominators({.count = blocks, .first_predecessor = d.first_predecessor, .predecessors = d.predecessors, .preorder = d.preorder, .vertex = d.vertex, .parent = d.parent, .reached = number}, d.work,\n                             d.dominator);\n",
    "            for (uint32_t w = 1; w <= number; w++)\n            {\n                d.dominator[d.vertex[w]] = d.vertex[w == 1 ? 1 : d.parent[w]];\n            }\n", suite_name="bytecode")
row("DQ5 a parameter's slot unwritten at the entry", BV,
    "d.written[slot] = kind == slot_kind_t::parameter ? 0 : _UNWRITTEN;", "d.written[slot] = _UNWRITTEN;", suite_name="bytecode")
row("DQ6 a result's argument read, not written", BV,
    "                                if (result)\n                                {\n                                    writes[write_count++] = given;", "                                if (result && !_reversion)\n                                {\n                                    writes[write_count++] = given;", flagged=True, suite_name="bytecode")
row("DQ7 a return leaving a result unwritten accepted", BV,
    "                                    _note(at, rule_t::result_unwritten, &first_violation, &first_rule);\n", "", suite_name="bytecode")
row("DQ8 the slots' writes unchecked", BV,
    "return verifier->records[index].slots_count == 0 || _check_written(verifier, index, blocks);", "return verifier->records[index].slots_count == 0 || _reversion || _check_written(verifier, index, blocks);", flagged=True, suite_name="bytecode")

# ---- 01-2's own: core's dominator tree ----
row("KQ1 each node's children over one another", "pyco-script/src/core/dominators.cpp",
    "children[first_child[parent] + placed[parent]++] = node;", "children[first_child[parent]] = node;", suite_name="core")
row("KQ2 a node's children counted at its own index", "pyco-script/src/core/dominators.cpp",
    "first_child[dominator[node] + 1]++;", "first_child[dominator[node]]++;", suite_name="core")

# ---- 01-2's own: the IR's slot rule and the builder's zero (R18) ----
row("IQ8 the IR's slots' writes unchecked", IW,
    "&& _check_slot_writes(&verifier) &&", "&& (_reversion || _check_slot_writes(&verifier)) &&", flagged=True, suite_name="ir")
row("IQ9 an IR parameter's slot unwritten at the entry", IW,
    "written.data[slot] = kind == slot_kind_t::parameter ? 0 : UNWRITTEN;", "written.data[slot] = UNWRITTEN;", suite_name="ir")
row("IQ10 an IR subtree's writes never undone", IW,
    "                while (logged > 0 && written.data[log.data[logged - 1]] == level)\n                {\n                    written.data[log.data[--logged]] = UNWRITTEN;\n                }\n", "", suite_name="ir")
row("IQ11 a struct ternary's slot not zeroed before its condition", IR,
    "            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &result, 1);\n", "", suite_name="ir")

# ---- 01-2's own: the layouts' depth and the checker's E9918 (R21) ----
# AQ65: one definition of a field's place and a struct's finish (`_place`, `_finish`), which lay_out and
# lay_out_records both call; 01-1's LY1-LY4 rewritten into it, and lay_out_records' own parts each changed alone,
# caught by records_lay_out_as_cpp_and_lay_out_do.
row("LY1 an empty struct of no bytes", BL,
    "            return {.size = count == 0 ? 1 : _aligned(placing.size, placing.alignment),", "            return {.size = count == 0 && !_reversion ? 1 : _aligned(placing.size, placing.alignment),", flagged=True, suite_name="bytecode", rewritten=True)
row("LY2 a struct's size not rounded to its alignment", BL,
    "            return {.size = count == 0 ? 1 : _aligned(placing.size, placing.alignment),", "            return {.size = count == 0 ? 1 : placing.size,", suite_name="bytecode", rewritten=True)
row("LY3 a field not at its alignment", BL,
    "            uint64_t offset = _aligned(placing->size, field.alignment);\n", "            uint64_t offset = placing->size;\n", suite_name="bytecode", rewritten=True)
row("LY4 a nested struct's alignment not raising its holder's", BL,
    "            placing->alignment = field.alignment > placing->alignment ? field.alignment : placing->alignment;",
    "            placing->alignment = field.size == field.alignment && field.alignment > placing->alignment ? field.alignment : placing->alignment;", suite_name="bytecode", rewritten=True)
row("LY5 a struct's depth not one past its fields'", BL,
    ".depth = placing.depth + 1};", ".depth = placing.depth};", suite_name="semantic")
row("LY6 a record of no fields finished as if it had one, by the loader alone", BL,
    "                layouts[index] = _finish(placing, fields.count);\n", "                layouts[index] = _finish(placing, fields.count + 1);\n", suite_name="bytecode")
row("LY7 a record's field offsets not advanced, by the loader alone", BL,
    "                    offsets[at++] = _place(&placing,", "                    offsets[at] = _place(&placing,", suite_name="bytecode")
row("SX17 a struct 65 deep accepted (E9918)", SD,
    "bool deep = layout.depth > bytecode::RECORD_DEPTH_MAXIMUM;", "bool deep = layout.depth > bytecode::RECORD_DEPTH_MAXIMUM + 1;", suite_name="semantic")

# ---- 01-2's own: the VM's frame memory and its rows (R4, R8, R17) ----
row("MQ1 a float32 field compared by its bits", VM,
    "                return core::from_bits<float32_t>(first) == core::from_bits<float32_t>(second);\n", "                return first == second;\n", suite_name="vm")
row("MQ2 a float64 field compared by its bits", VM,
    "                return core::from_bits<float64_t>(first) == core::from_bits<float64_t>(second);\n", "                return first == second;\n", suite_name="vm")
row("MQ3 every record compared by its bytes", VM,
    "                if (bytecode::record_plain(verified, top.record))\n", "                if (true)\n", suite_name="vm")
row("MQ4 `!=` as `==`", VM,
    "registers[_a(word)] = equal == ((word >> 24) == bytecode::code_of(opcode_t::equal_records)) ? 1 : 0;", "registers[_a(word)] = equal ? 1 : 0;", suite_name="vm")
row("MQ5 a copy of 4 bytes whatever its record", VM,
    "reinterpret_cast<const uint8_t *>(registers[_b(word)]), bytecode::record_layout(context->program, pc[1] >> 8).size);", "reinterpret_cast<const uint8_t *>(registers[_b(word)]), 4);", suite_name="vm")
row("MQ6 a zeroing of 4 bytes whatever its record", VM,
    "memset(reinterpret_cast<uint8_t *>(registers[_a(word)]), 0, bytecode::record_layout(context->program, pc[1] >> 8).size);", "memset(reinterpret_cast<uint8_t *>(registers[_a(word)]), 0, 4);", suite_name="vm")
row("MQ7 a constant's copy of 4 bytes", VM,
    "memcpy(reinterpret_cast<uint8_t *>(registers[_a(word)]), constant.bytes.data, constant.bytes.count);", "memcpy(reinterpret_cast<uint8_t *>(registers[_a(word)]), constant.bytes.data, 4);", suite_name="vm")
row("MQ8 an int8 field not sign-extended", VM,
    "                return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(*at)));\n", "                return *at;\n", suite_name="vm")
row("MQ9 a return keeping its frame's memory", VM,
    "            context->chunk = frame->chunk;\n            context->used = frame->used;\n", "", suite_name="vm")
row("MQ10 a frame's memory past its chunk's end", VM,
    "bool fits = context->chunk < context->chunk_count && context->used + needed <= context->chunks[context->chunk].size;", "bool fits = context->chunk < context->chunk_count;", suite_name="vm")
row("MQ11 a frame's memory at the chunk's start", VM,
    "                frame->memory = context->chunks[context->chunk].bytes + context->used;\n", "                frame->memory = context->chunks[context->chunk].bytes;\n", suite_name="vm")

# ---- 01-2's own: the evaluator's memory model (R13) ----
row("EQ1 the evaluator's records past 64 deep assumed", EV,
    "layout.size <= bytecode::MEMORY_BYTES_MAXIMUM && layout.depth <= bytecode::RECORD_DEPTH_MAXIMUM", "layout.size <= bytecode::MEMORY_BYTES_MAXIMUM", suite_name="bytecode")

# ---- 01-2's own: the block fuzz's struct seeds and mutations (R20) ----
row("FQ1 the block fuzz without its struct seeds", FZ,
    " || !_add_struct_seeds(blocks))", ")", suite_name="spec",
    also=[(FZ, "static bool _add_struct_seeds(core::array_t<_corpus_block_t> *blocks)\n", "[[maybe_unused]] static bool _add_struct_seeds(core::array_t<_corpus_block_t> *blocks)\n")])
row("FQ2 the memory sections never mutated", FZ,
    "        const bytecode::_extent_t &extent = header->sections[static_cast<uint32_t>(sections[test::below(random, 5)])];\n        if (extent.size < 4)\n",
    "        const bytecode::_extent_t &extent = header->sections[static_cast<uint32_t>(sections[test::below(random, 5)])];\n        if (extent.size < 4 || _reversion)\n", flagged=True, suite_name="spec")
row("FQ3 the memory rows' operands never mutated", FZ,
    "        if (_pick_of_format(program, random, _is_memory, &offset, &instruction))\n", "        if (false && _pick_of_format(program, random, _is_memory, &offset, &instruction))\n", suite_name="spec")

# ---- R20 as amended: the verifier rows the debug net caught, run on release, where each case alone must catch them;
# and MQ8, which the VM's net caught, to show whether its case holds the VM to the evaluator alone ----
row("VQ11r a function's slots uncapped, on release", BV,
    "            if (record.slots_count > referable)\n", "            if (record.slots_count > referable && !_reversion)\n", flagged=True, suite_name="bytecode", preset="release")
row("VQ44r a slot past the cap accepted, on release", BV,
    "            if (record.slots_count > referable)\n", "            if (record.slots_count > referable + 1)\n", suite_name="bytecode", preset="release")
row("VQ12r a memory slot after a parameter's accepted, on release", BV,
    "if (parameters + results > 0 || slot.place < *memory", "if (slot.place < *memory", suite_name="bytecode", preset="release")
row("VQ15r more address parameters than slots accepted, on release", BV,
    "return addresses == parameters + results;", "return addresses >= parameters + results;", suite_name="bytecode", preset="release")
row("MQ8r an int8 field not sign-extended, on release", VM,
    "                return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(*at)));\n", "                return *at;\n", suite_name="vm", preset="release")

# ---- AQ66: a case per rejecting branch, each of these broken alone (the auditor's plants O, D, Q, C and S, L, E, R) ----
row("VQ47 a record field typed between the scalars and the records accepted (record_field)", BV,
    "(type < RECORD_BASE || type - RECORD_BASE >= record)", "(type >= RECORD_BASE && type - RECORD_BASE >= record)", suite_name="bytecode")
row("VQ47r a record field typed between the scalars and the records accepted, on release", BV,
    "(type < RECORD_BASE || type - RECORD_BASE >= record)", "(type >= RECORD_BASE && type - RECORD_BASE >= record)", suite_name="bytecode", preset="release")
row("VQ50 a second reference's record unchecked (reference_record)", BV,
    "            for (uint32_t reference = 0; reference < reference_count; reference++)\n            {\n                uint32_t held =",
    "            for (uint32_t reference = 0; reference < reference_count && reference < 1; reference++)\n            {\n                uint32_t held =", suite_name="bytecode")
row("VQ51 a constant's nested records never walked", BV,
    "                verifier->walk.data[verifier->walk.count++] = uint64_t(type - RECORD_BASE) << 32;\n",
    "                verifier->walk.data[verifier->walk.count++] = uint64_t(type - RECORD_BASE) << 32 | _fields_of(verifier, type - RECORD_BASE).count;\n", suite_name="bytecode")
row("VQ52 a stored value's type unchecked (operand_type)", BV,
    "if (!set_within(_set_of(frame[value]), static_cast<type_t>(type)))", "if (!set_within(_set_of(frame[value]), static_cast<type_t>(type)) && !_reversion)", flagged=True, suite_name="bytecode")
row("VQ53 a copy through a read-only reference (reference_mutable)", BV,
    " || format == format_t::memory_copy || format == format_t::memory_zero", " || format == format_t::memory_zero", suite_name="bytecode")
row("VQ54 a zero through a read-only reference (reference_mutable)", BV,
    " || format == format_t::memory_zero || format == format_t::memory_constant;", " || format == format_t::memory_constant;", suite_name="bytecode")
row("VQ55 a constant copied through a read-only reference (reference_mutable)", BV,
    " || format == format_t::memory_zero || format == format_t::memory_constant;", " || format == format_t::memory_zero;", suite_name="bytecode")
row("MQ12 a plain record compared a byte short", VM,
    "memcmp(left + top.offset, right + top.offset, bytecode::record_layout(verified, top.record).size)", "memcmp(left + top.offset, right + top.offset, bytecode::record_layout(verified, top.record).size - 1)", suite_name="vm")
row("IQ12 a field's copy taken for a whole write of its slot", IW,
    "bool whole = index >= first_whole && (form == form_t::call || index == 0) && access.index_count == 0;", "bool whole = index >= first_whole && (form == form_t::call || index == 0);", suite_name="ir")

# ---- AQ67: a constant's bytes no field covers held at zero ----
row("VQ48 a constant's padding between fields unchecked", BV,
    "if (!_zero_between(bytes, covered, at) || !is_canonical(", "if (!is_canonical(", suite_name="bytecode")
row("VQ49 a constant's tail unchecked", BV,
    "            return _zero_between(bytes, covered, verifier->layouts.data[record].size);\n", "            return true;\n", suite_name="bytecode")
row("EQ2 the evaluator's constant padding unchecked", EV,
    "                    for (uint64_t padding = covered; padding < at && *canonical; padding++)\n                    {\n                        *canonical = bytes[padding] == 0;\n                    }\n", "", suite_name="bytecode")

# ---- AQ66's sweep: the memory rules' other rejecting branches, each with a case of its own. A branch whose loss only
# reads out of bounds, caught by its rule's other checks on debug, runs on sanitize, where ASan sees the read ----
row("VQ56s a constant's record unchecked, on sanitize", BV,
    "bool held = entry[0] < verifier->record_count && entry[2] ==", "bool held = entry[2] ==", suite_name="bytecode", preset="sanitize")
row("VQ57 a constant not where the previous ended accepted", BV,
    " && entry[1] == first && first + entry[2]", " && first + entry[2]", suite_name="bytecode")
row("VQ58s a constant past the bytes read, on sanitize", BV,
    " && entry[1] == first && first + entry[2] <= verifier->memory_bytes_size;", " && entry[1] == first;", suite_name="bytecode", preset="sanitize")
row("VQ59 a slot of no kind accepted", BV,
    "if (static_cast<uint32_t>(slot.kind) >= SLOT_KIND_COUNT || slot.record >= verifier->record_count)", "if (slot.record >= verifier->record_count)", suite_name="bytecode")
row("VQ60s a slot's record unchecked, on sanitize", BV,
    "if (static_cast<uint32_t>(slot.kind) >= SLOT_KIND_COUNT || slot.record >= verifier->record_count)", "if (static_cast<uint32_t>(slot.kind) >= SLOT_KIND_COUNT)", suite_name="bytecode", preset="sanitize")
row("VQ61 a slot before the previous one's end accepted", BV,
    "if (parameters + results > 0 || slot.place < *memory || ", "if (parameters + results > 0 || ", suite_name="bytecode")
row("VQ62 parameter slots out of order accepted", BV,
    "if (results > 0 || slot.place != parameters++)", "if (results > 0 || (slot.place != parameters++ && !_reversion))", flagged=True, suite_name="bytecode")
row("VQ63 result slots out of order accepted", BV,
    "                    if (slot.place != results++)\n", "                    if (slot.place != results++ && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VQ64 a frame access past every slot unchecked", BV,
    "if (!held || !_field_at(verifier, held->record, instruction.word - held->place, instruction.b))", "if (!_field_at(verifier, held->record, instruction.word - held->place, instruction.b))", suite_name="bytecode")
row("VQ65 an address past every slot unchecked", BV,
    "if (slot == UINT32_MAX || verifier->slots[record.slots_first + slot].place != instruction.word)", "if (verifier->slots[record.slots_first + slot].place != instruction.word)", suite_name="bytecode")
row("VQ66 a value passed for an address parameter", BV,
    "if (address != _is_reference(state))", "if (!address && _is_reference(state))", suite_name="bytecode")
row("DQ11 a copy from a slot needing no whole write", BV,
    "                        case format_t::memory_copy:\n                            reads[read_count++] = _state_slot(frame[instruction.b]);\n",
    "                        case format_t::memory_copy:\n", suite_name="bytecode")
row("DQ12 a comparison's second slot needing no whole write", BV,
    "                            reads[read_count++] = _state_slot(frame[instruction.b]);\n                            reads[read_count++] = _state_slot(frame[instruction.c]);\n",
    "                            reads[read_count++] = _state_slot(frame[instruction.b]);\n", suite_name="bytecode")
row("DQ13 a comparison's first slot needing no whole write", BV,
    "                            reads[read_count++] = _state_slot(frame[instruction.b]);\n                            reads[read_count++] = _state_slot(frame[instruction.c]);\n",
    "                            reads[read_count++] = _state_slot(frame[instruction.c]);\n", suite_name="bytecode")
row("IQ13 an IR return leaving a struct result unwritten accepted", IW,
    "                                if (written.data[results.data[result]] == UNWRITTEN)\n", "                                if (written.data[results.data[result]] == UNWRITTEN && !_reversion)\n", flagged=True, suite_name="ir")
# The three whose debug catch is a crash from dereferencing a missing slot, on sanitize too, where ASan reports the read.
row("VQ64s a frame access past every slot unchecked, on sanitize", BV,
    "if (!held || !_field_at(verifier, held->record, instruction.word - held->place, instruction.b))", "if (!_field_at(verifier, held->record, instruction.word - held->place, instruction.b))", suite_name="bytecode", preset="sanitize")
row("VQ65s an address past every slot unchecked, on sanitize", BV,
    "if (slot == UINT32_MAX || verifier->slots[record.slots_first + slot].place != instruction.word)", "if (verifier->slots[record.slots_first + slot].place != instruction.word)", suite_name="bytecode", preset="sanitize")
row("VQ66s a value passed for an address parameter, on sanitize", BV,
    "if (address != _is_reference(state))", "if (!address && _is_reference(state))", suite_name="bytecode", preset="sanitize")
row("VQ65r an address past every slot unchecked, on release", BV,
    "if (slot == UINT32_MAX || verifier->slots[record.slots_first + slot].place != instruction.word)", "if (verifier->slots[record.slots_first + slot].place != instruction.word)", suite_name="bytecode", preset="release")

# ---- AQ68: the disassembler's fallbacks for what no verified program holds, each shown by a number ----
DS = "pyco-script/src/bytecode/disassembler.cpp"
row("XQ1 a memory row of type 255 shown untyped", DS,
    "            if (typed)\n", "            if (typed && type_byte != UINT8_MAX)\n", suite_name="bytecode")
row("XQ2 a memory row past the types shown as int64", DS,
    "                    _text(disassembly, core::text(\"type \"));\n                    _unsigned(disassembly, type_byte);\n",
    "                    _text(disassembly, type_name(type));\n", suite_name="bytecode")
row("XQ3 a slot past the kinds shown without its kind", DS,
    "                    _text(disassembly, core::text(\"kind \"));\n                    _unsigned(disassembly, kind);\n",
    "                    _text(disassembly, core::text(\"kind\"));\n", suite_name="bytecode")
row("XQ4 a record field past the types shown as a record", DS,
    "                    else if (type >= RECORD_BASE)\n", "                    else if (type >= TYPE_COUNT)\n", suite_name="bytecode")

# ---- AQ69: the evaluator holds memory well-typed itself, in trusting mode a gap the verifier left. A load's check
# stands behind the slots' order, so its rows take the order's overlap check too, and the bool of 5 then runs unseen;
# with the overlap check alone gone, the loads still name it, and two points sharing bytes are what that row's
# catch rests on ----
row("EQ3 the evaluator's frame loads unchecked, past slots that overlap", EV,
    "                        registers[instruction.a] = _field_bits(bytes, type);\n                        if (!_assumed(&machine, assumption_t::memory, bytecode::is_canonical(static_cast<bytecode::type_t>(type), registers[instruction.a])))\n",
    "                        registers[instruction.a] = _field_bits(bytes, type);\n                        if (false)\n", suite_name="bytecode",
    also=[(EV, "held = !others && slot.place >= end && ", "held = !others && (_reversion || slot.place >= end) && ")], flagged=True)
row("EQ4 the evaluator's loads through a reference unchecked, past slots that overlap", EV,
    "                        registers[instruction.a] = _field_bits(referred.bytes + instruction.word, type);\n                        if (!_assumed(&machine, assumption_t::memory, bytecode::is_canonical(static_cast<bytecode::type_t>(type), registers[instruction.a])))\n",
    "                        registers[instruction.a] = _field_bits(referred.bytes + instruction.word, type);\n                        if (false)\n", suite_name="bytecode",
    also=[(EV, "held = !others && slot.place >= end && ", "held = !others && (_reversion || slot.place >= end) && ")], flagged=True)
row("EQ5 the evaluator's memory slots overlapping accepted", EV,
    "held = !others && slot.place >= end && ", "held = !others && (_reversion || slot.place >= end) && ", flagged=True, suite_name="bytecode")
row("EQ6 the evaluator's memory slot after another kind accepted", EV,
    "held = !others && slot.place >= end && ", "held = slot.place >= end && ", suite_name="bytecode")
row("EQ7 the evaluator's misaligned memory slot accepted", EV,
    " && slot.place % layout.alignment == 0 && ", " && ", suite_name="bytecode")

# ---- AQ73: the block corpus held to each block's recorded verdict; CB1 (rows_003_10_3_2.py) stands as it is, its
# block remade at version 3 ----
SC = "tests/spec/coverage_runs.cpp"
row("QB1 a corpus block's verdict unchecked", SC,
    "            kept_verdict = named && verified != bytecode::verified_t::refused && core::equal({.data = found.bytes.data, .length = found.bytes.count}, recorded);\n",
    "            kept_verdict = _reversion || (named && verified != bytecode::verified_t::refused && core::equal({.data = found.bytes.data, .length = found.bytes.count}, recorded));\n",
    flagged=True, suite_name="spec")

# ---- AQ74: VQ7 held by a constant whose size alone is wrong, the program's one (its 16-byte case); VQ7s, tried on
# sanitize for the empty constant's walk past its section, withdrawn (the auditor, at trial 1103c) ----
RETIRED["VQ7s"] = ("redundant: its only catch on sanitize is the same deterministic FAIL VQ7 gets on debug (the 16-byte "
                   "case); the empty constant's read past its section stays inside the block allocation's slack, where "
                   "ASan cannot see it (trial 1103c)")
