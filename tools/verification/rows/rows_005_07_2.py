# 005-07-2's rows: 07-1's carried (rows_005_07_1.py, its own chain before it), then stage 07's second half
# (plans/005-data 07-2): AQ252's strings read once a pass, AQ253's reference loop over a constant, and R12's type
# that holds a map of itself (AQ254). Each row reverts one fix alone.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_07_1.py"), encoding="utf-8").read(), globals())

# ---- AQ253: a reference loop over a module's constant ----------------------------------------------------------------
row("KC1 a reference loop over a constant E0909 again (AQ253)", 'pyco-script/src/semantic/bodies.cpp',
    '            return _walk_root(checker, context, subject)._value != 0 || _constant_root(checker, context, subject)._value != 0;\n',
    '            return _walk_root(checker, context, subject)._value != 0;\n', suite_name='semantic')
row("KC2 a `&mutable` loop over a constant not E0915 (AQ253)", 'pyco-script/src/semantic/bodies.cpp',
    '            if ((written._value != 0 && !assignable) || (written._value == 0 && _constant_root(checker, context, subject)._value != 0))\n',
    '            if (written._value != 0 && !assignable)\n', suite_name='semantic')

# ---- AQ252: a string constant's bytes read once a pass (cost rows: the API suite's ladder, pass 2) ---------------------
row("SO1 the IR copying a string constant's bytes at every use (AQ252)", 'pyco-script/src/ir/builder.cpp',
    '            if (const uint32_t *found = core::find(&ir->_by_string, value._value))\n',
    '            if (const uint32_t *found = false ? core::find(&ir->_by_string, value._value) : nullptr)\n', suite_name='api')
row("SO2 codegen giving an IR string to the pool at every use (AQ252)", 'pyco-script/src/codegen/structures.cpp',
    '            if (state->string_indices.data[string] != _NONE)\n',
    '            if (false)\n', suite_name='api')

# ---- R12: a type that holds a map of itself (AQ254) ----------------------------------------------------------------
row("MV1 the verifier refusing a map's later value record (R12)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    uint32_t limit = array || (map && field == 1) ? verifier->record_count : record;\n',
    '                    uint32_t limit = array ? verifier->record_count : record;\n', suite_name='bytecode')
row("MV2 the verifier's record chain through arrays alone (R12)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '            if (!array && !_is_map(verifier, record))\n',
    '            if (!array)\n', suite_name='bytecode')
row("MV3 a map insert of its own holder accepted by the bytecode verifier (R12)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                            if (opcode == opcode_t::map_insert && _source_meets_destination(verifier, record, frame[instruction.a], frame[instruction.c]))\n',
    '                            if (false)\n', suite_name='bytecode')
row("MV4 the verifier refusing a map form's later value form (R12)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '            if (form.kind == text_kind_t::array || (form.kind == text_kind_t::map && field == 1))\n',
    '            if (form.kind == text_kind_t::array)\n', suite_name='codegen')
row("MV5 codegen making a map's record after its value's (R12)", 'pyco-script/src/codegen/structures.cpp',
    '                if (row.kind == ir::structure_kind_t::map)\n',
    '                if (false)\n', suite_name='codegen')
row("MV6 codegen's map form waiting on every child (R12)", 'pyco-script/src/codegen/structures.cpp',
    '                bool map = row.kind == ir::text_kind_t::map;\n',
    '                bool map = false;\n', suite_name='codegen')
row("MV7 the builder inserting a value that meets its map's chain (R12)", 'pyco-script/src/ir/builder.cpp',
    '                places[place_count - 1] = _apart_from(builder, places[place_count - 1], map_place, value_type, range);\n',
    '', suite_name='codegen')
row("MV8 the IR verifier accepting a map insert of its own holder (R12)", 'pyco-script/src/ir/ir_verifier.cpp',
    '                if (held && is_structure(value) && _source_meets_array(verifier, row, map_access, access - 1))\n',
    '                if (false)\n', suite_name='ir')
row("MV9 the evaluator refusing a map's later value record (R12)", 'tests/evaluator/evaluator.cpp',
    '                    if (!_assumed(machine, assumption_t::memory, earlier || ((array || (map && field == 1)) && any) || (!enumeration && !optional && type < bytecode::TYPE_COUNT)))\n',
    '                    if (!_assumed(machine, assumption_t::memory, earlier || (array && any) || (!enumeration && !optional && type < bytecode::TYPE_COUNT)))\n', suite_name='codegen')
row("MV10 the interpreter releasing a map's entries by recursion (R12)", 'tests/interpreter/interpreter.cpp',
    '            if ((ir::is_structure(map->key) || ir::is_structure(map->value)) && map->length > 0)\n            {\n                map->next = queue->maps;\n                queue->maps = map;\n                return;\n            }\n',
    '            if ((ir::is_structure(map->key) || ir::is_structure(map->value)) && map->length > 0)\n            {\n                _release_entries(machine, map, queue);\n                return;\n            }\n', suite_name='codegen')
row("MV11 the evaluator releasing a map's entries by recursion (R12)", 'tests/evaluator/evaluator.cpp',
    '            map->next = machine->map_release_queue;\n            machine->map_release_queue = word;\n            return machine->releasing || _drain_releases(machine);\n',
    '            bool held = true;\n            uint64_t key_size = _stride_of(machine, map->key);\n            for (uint32_t position = 0; position < map->length && held; position++)\n            {\n                uint8_t *entry = _entry_of(machine, map, position);\n                held = _count_part(machine, map->key, entry, _counting_t::release) && _count_part(machine, map->value, entry + key_size, _counting_t::release);\n            }\n            _free_map(machine, word);\n            return held;\n', suite_name='codegen')

# ---- R7: reference loops over a map, and AQ255's positions ---------------------------------------------------------
row("MV12 a place in a map's value laid out by the map's key (R7)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                uint32_t element = _fields_of(verifier, holder).data[_is_map(verifier, holder) ? 1 : 0];\n',
    '                uint32_t element = _fields_of(verifier, holder).data[0];\n', suite_name='bytecode')
row("MV13 a map value's writable binding held as a write (R7)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '            bool binding = instruction.opcode == opcode_t::array_element_mutable || instruction.opcode == opcode_t::fixed_element_mutable || instruction.opcode == opcode_t::map_value_element_mutable;\n            bool scalar_store',
    '            bool binding = instruction.opcode == opcode_t::array_element_mutable || instruction.opcode == opcode_t::fixed_element_mutable;\n            bool scalar_store', suite_name='spec')
row("MV14 a `&mutable` loop's map not made its own before its first position (R7)", 'pyco-script/src/ir/builder.cpp',
    '            if (writable)\n            {\n                _emit_places(builder, opcode_t::map_own, nullptr, 0, nullptr, 0, 0, range, &entries, 1);\n',
    '            if (false)\n            {\n                _emit_places(builder, opcode_t::map_own, nullptr, 0, nullptr, 0, 0, range, &entries, 1);\n', suite_name='codegen')
row("MV15 the VM's map_value_store writing a shared block (R7)", 'pyco-script/src/vm/vm.cpp',
    '                if (_word_at(slot) != 0 && _own_map(context, slot, types.key, types.value, false) == nullptr)\n                {\n                    return bytecode::trap_t::out_of_memory;\n                }\n                if (opcode == opcode_t::map_own)\n',
    '                if (opcode == opcode_t::map_own && _word_at(slot) != 0 && _own_map(context, slot, types.key, types.value, false) == nullptr)\n                {\n                    return bytecode::trap_t::out_of_memory;\n                }\n                if (opcode == opcode_t::map_own)\n', suite_name='vm')
row("MV16 the evaluator's block never compacted by a removal (AQ255)", 'tests/evaluator/evaluator.cpp',
    '                own->length--;\n                if (_map_compacts(own->used, own->length))\n',
    '                own->length--;\n                if (false)\n', suite_name='vm')

# ---- R20: one key's value bound in place, and AQ256's single E1101 -------------------------------------------------
row("KB1 any value taken by a reference binding, no E0916 (R20)", 'pyco-script/src/semantic/bodies.cpp',
    '            if (!same(operand.type, TYPE_ERROR) && !indexed)\n',
    '            if (!same(operand.type, TYPE_ERROR) && false)\n', suite_name='semantic')
row("KB2 a reference binding's block holding nothing (R20)", 'pyco-script/src/semantic/bodies.cpp',
    '                if (held._value != 0 && spanned == count - 1)\n',
    '                if (false)\n', suite_name='semantic')
row("KB3 the parser dropping a binding's `&` (R20)", 'pyco-script/src/syntax/parser.cpp',
    '            return parser->skipping ? 0 : _node(parser, node_kind_t::binding_condition, first_token, _previous(parser), bindings, value, flags);\n',
    '            return parser->skipping ? 0 : _node(parser, node_kind_t::binding_condition, first_token, _previous(parser), bindings, value, static_cast<uint8_t>(flags & 0));\n', suite_name='semantic')
row("KB4 a `&mutable` binding's position taken on a shared block (R20)", 'pyco-script/src/ir/builder.cpp',
    '            if (writable)\n            {\n                _emit_places(builder, opcode_t::map_own, nullptr, 0, nullptr, 0, 0, range, entries, 1);\n',
    '            if (false)\n            {\n                _emit_places(builder, opcode_t::map_own, nullptr, 0, nullptr, 0, 0, range, entries, 1);\n', suite_name='codegen')
row("KB5 the VM's map_find giving 0 for an absent key (R20)", 'pyco-script/src/vm/vm.cpp',
    '                registers[a] = entry != UINT32_MAX ? entry : UINT64_MAX; // -1, an int32\'s canonical bits\n',
    '                registers[a] = entry != UINT32_MAX ? entry : 0;\n', suite_name='vm')
row("KB6 the evaluator's map_find giving 0 for an absent key (R20)", 'tests/evaluator/evaluator.cpp',
    '                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, present ? found : UINT64_MAX));\n',
    '                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, present ? found : 0));\n', suite_name='vm')
row("AE1 a postfix target's path checked twice, E1101 twice (AQ256)", 'pyco-script/src/semantic/bodies.cpp',
    '            if (!postfix)\n            {\n                _loop_use(checker, context, target);\n',
    '            if (true)\n            {\n                _loop_use(checker, context, target);\n', suite_name='semantic')
row("GL1 a binding's bound list not lent while its push's argument is written, `v.push(v.pop())` E0511 (07 R20)", 'tests/generator/generator.cpp',
    '                uint32_t lent = _lend(state, bound);\n',
    '                uint32_t lent = true ? state->lent_count : _lend(state, bound);\n', suite_name='generator')
row("TT1 a map's index through `this` written as the read's optional (AQ260)", 'pyco-script/src/semantic/bodies.cpp',
    '            return _written_type(checker, context, written, operand.type);\n',
    '            return operand.type;\n', suite_name='codegen')
row("TT3 TT1's edit met by the generator's counter (AQ260)", 'pyco-script/src/semantic/bodies.cpp',
    '            return _written_type(checker, context, written, operand.type);\n',
    '            return true ? operand.type : _written_type(checker, context, written, operand.type);\n', suite_name='generator')
row("TT2 a write through `this`'s map's element not E0905 (AQ260)", 'pyco-script/src/semantic/bodies.cpp',
    '            checker->body.writing_target = true;\n            _operand_t operand = _results_or_value(checker, context, written, TYPE_NONE);\n',
    '            checker->body.writing_target = writing;\n            _operand_t operand = _results_or_value(checker, context, written, TYPE_NONE);\n', suite_name='semantic')
row("KH1 a binding's E0909 and E0915 at its whole index again (AQ259)", 'pyco-script/src/semantic/bodies.cpp',
    '                _held_place(checker, context, value, map, writable);\n',
    '                _held_place(checker, context, value, false ? map : _range(context, value), writable);\n', suite_name='semantic')

# ---- older rows whose lines 07-2 moved, each rewritten to the code as it stands, its edit as before ------------------
# The checks a reference loop's collection takes are `_held_place`'s now, shared with R20's binding; the generator's
# hiding is `_hide`'s, shared by the walks and the binding; R12 widened the verifier's and codegen's record and form
# lines to maps; AQ255's model counts only a live entry's key.
row("RX15 a reference loop's array left in scope in its body (06-3, E1101)", 'tests/generator/generator.cpp',
    '                state->scope.data[hidden.index].type = ir::TYPE_NONE;',
    '                state->scope.data[hidden.index].type = hidden.type;', suite_name='generator', rewritten=True)
row("RX53 a `&mutable` loop no write of a by-value walk's array (AQ211)", 'pyco-script/src/semantic/bodies.cpp',
    '            else if (written._value != 0)\n            {\n                _wrote_in_place(checker, written);\n            }',
    '            else if (written._value != 0)\n            {\n                PYCO_SCRIPT_UNUSED(written);\n            }', suite_name='vm', rewritten=True)
row("RX54 a `&mutable` loop over a collection that can't be assigned not reported (AQ210)", 'pyco-script/src/semantic/bodies.cpp',
    '                diagnostics::report(checker->diagnostics, code_t::e0915, at);',
    '                PYCO_SCRIPT_UNUSED(at);', suite_name='semantic', rewritten=True)
row("RX55 `this` taken as assignable in a plain method's `&mutable` loop (AQ210)", 'pyco-script/src/semantic/bodies.cpp',
    '                assignable = (_row(checker, {written._value - 1}).flags & SYMBOL_MUTABLE) != 0; // `this` in a mutable method',
    '                assignable = true;', suite_name='semantic', rewritten=True)
row("TR3 the block's array record held to an earlier element, a tree's block refused (R25)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    uint32_t limit = array || (map && field == 1) ? verifier->record_count : record;',
    '                    uint32_t limit = record;', suite_name='bytecode', rewritten=True)
row("TR7 codegen's array form made after its element's, round the cycle (R25)", 'pyco-script/src/codegen/structures.cpp',
    '                bool later = (array || map) && state->text_forms.data[element] == _NONE;',
    '                bool later = false; array = false;', suite_name='codegen', rewritten=True)
row("TR19 the forms' walk pushing every child without a form at once, past its bound with no cycle (AQ233)", 'pyco-script/src/codegen/structures.cpp',
    'child < (map ? held_child : row.child_count) && row.kind != ir::text_kind_t::enumeration && !array && !pending; child++)',
    'child < (map ? held_child : row.child_count) && row.kind != ir::text_kind_t::enumeration && !array; child++)', suite_name='codegen', rewritten=True)
row("MB4 the evaluator not charging a program map's copy its keys' hashes (AQ248)", 'tests/evaluator/evaluator.cpp',
    '                    rehashed += map->dead.data[entry] == 0 ? _key_text(machine, key, _entry_of(machine, map, entry)) : 0;\n',
    '', suite_name='vm', rewritten=True)
