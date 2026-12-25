# 006-05-1-2's rows: 05-1's (rows_006_05_1.py, its chain before it), then those over the tools 05-1 was cut without: the
# compile-time VM's reach and the charge sites' (plans/006-abstraction 05 R1, R2, R11), the catalogue's labels (R13) and
# the work charge's measure (R15).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_05_1.py"), encoding="utf-8").read(), globals())

CODES = 'tests/coverage/codes.cpp'
LINES = 'tools/verification/compile_time_lines.py'
CODES_SELF_TEST = 'pyco-script-coverage-codes-self-test'
LINES_SELF_TEST = 'pyco-script-compile-time-lines-self-test'

# ---- the compile-time VM's reach over the generator's programs, by the codes tool's self-test ----
row("CTP2 a name dispatched for exactly the least programs called short (R1)", CODES,
    'short_of += programs[place] < REACHED_LEAST &&', 'short_of += programs[place] <= REACHED_LEAST &&', suite_name='runner', preset='coverage', ctest=CODES_SELF_TEST)
row("CTP4 a `none:` reason not held to every process (R11)", CODES,
    'entry.mark == _mark_t::none && dispatched > 0', 'entry.mark == _mark_t::none && dispatched > 0 && false', suite_name='runner', preset='coverage', ctest=CODES_SELF_TEST)
row("CTP5 a `gap:` reason no process reached accepted (R11)", CODES,
    'entry.mark == _mark_t::gap && dispatched == 0', 'entry.mark == _mark_t::gap && dispatched == 0 && false', suite_name='runner', preset='coverage', ctest=CODES_SELF_TEST)

# 005/11's and 006/04's rows over the same tool, rewritten for the two VMs' one reader and one judge (R1).
row("CCR1 a thin name of the generator's, unlisted, passed (R4: pyco-script-coverage-codes)", CODES,
    'uint32_t short_of = _short_of(programs.run, list);', 'uint32_t short_of = _short_of(programs.run, list) * 0;', suite_name='runner', preset='coverage', ctest=CODES_SELF_TEST, rewritten=True)
row("CCR2 a programs file cut short of a name passed (AQ351: pyco-script-coverage-codes)", CODES,
    'if (names[object] != _names_whole())', 'if (names[object] != _names_whole() && false)', suite_name='runner', preset='coverage', ctest=CODES_SELF_TEST, rewritten=True)
row("CCR3 a thin name of the compile-time VM's, unlisted, passed (006/05 R1: pyco-script-coverage-codes)", CODES,
    'uint32_t short_of = _short_of(programs.compiled, list);', 'uint32_t short_of = _short_of(programs.compiled, list) * 0;', suite_name='runner', preset='coverage', ctest=CODES_SELF_TEST, rewritten=True)
row("CCR4 a listed name of the compile-time VM's that the programs dispatched passed (R11: pyco-script-coverage-codes)", CODES,
    'if (drawn >= REACHED_LEAST)', 'if (drawn >= REACHED_LEAST && false)', suite_name='runner', preset='coverage', ctest=CODES_SELF_TEST, rewritten=True)

# ---- the charge sites' coverage, by compile_time_lines.py's self-test (R2) ----
row("CS1 the run's object's counts taken for a site's (R2)", LINES,
    "if COMPILE_TIME_RECORD not in function['name']:", "if 'pyco_script2vm' not in function['name']:", suite_name='runner', ctest=LINES_SELF_TEST)
row("CS2 a site at none passed (R2)", LINES,
    'if site.count == 0 and reason is None:', 'if site.count == 0 and reason is None and False:', suite_name='runner', ctest=LINES_SELF_TEST)
row("CS3 a stale site's reason accepted (R2)", LINES,
    'if site.count > 0 and reason is not None:', 'if site.count > 0 and reason is not None and False:', suite_name='runner', ctest=LINES_SELF_TEST)

# ---- the labels and notes the catalogue promises (R13), by label_check.py's self-test and its entry over the tree ----
HELD = 'tools/verification/label_check.py'
HELD_SELF_TEST = 'pyco-script-labels-held-self-test'
row("LBL1 a promise held by nothing passed (R13)", HELD,
    'for code, kind in sorted(promised - set(texts) - set(listed)):', 'for code, kind in sorted(promised - set(texts) - set(listed) - promised):', suite_name='runner', ctest=HELD_SELF_TEST)
row("LBL2 a line for what a case's text holds passed as if it weren't (R13)", HELD,
    'elif (code, kind) in texts:', 'elif (code, kind) in texts and False:', suite_name='runner', ctest=HELD_SELF_TEST)
row("LBL3 a listed case that no longer names its code passed (R13, the auditor's)", HELD,
    'elif case and not re.search(', 'elif case and False and not re.search(', suite_name='runner', ctest=HELD_SELF_TEST)
row("LBL4 the note on `**` dropped (R13: the catalogue's E0314)", 'pyco-script/src/syntax/parser.cpp',
    '            diagnostics::note(parser->diagnostics, core::text("Pyco Script has no power operator: `math.pow(x, y)` raises a float to a power."));\n', '')

# ---- the work charge's measure (R15, AQ525, AQ526), by charge_measure.py's self-test ----
MEASURE = 'tools/verification/charge_measure.py'
MEASURE_SELF_TEST = 'pyco-script-charge-measure-self-test'
row("CMT1 runs of two binaries read as one measure (R15)", MEASURE,
    'if len(binaries) != 1 or "" in binaries:', 'if (len(binaries) != 1 or "" in binaries) and False:', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT2 two runs at one place of the stack read as two (R15)", MEASURE,
    'if len(names) > 1 or place == "":', 'if (len(names) > 1 or place == "") and False:', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT3 two fixed charges decided through one another given figures (AQ526)", MEASURE,
    'if found := cycles(kinds):', 'if (found := cycles(kinds)) and False:', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT4 a fixed charge past its row's cost not named (AQ525)", MEASURE,
    '> OVER[0] + OVER[1] * cost]', '> OVER[0] + OVER[1] * cost and False]', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT5 a rate rounded down (R15)", MEASURE,
    'return max(1, math.ceil(left / sum(', 'return max(1, math.floor(left / sum(', suite_name='runner', ctest=MEASURE_SELF_TEST)

# ---- AQ562: a type's text held to its bound, an instance charged its name (type_names.cpp) ----
TNM = 'pyco-script/src/semantic/type_names.cpp'
row("TNM1 a type past the bound stopped where the bound falls (AQ562, _append_type)", TNM,
    'if (_fits(&writer, type, operand))', 'if (_fits(&writer, type, operand) || writer.kept)', suite_name='semantic')
row("TNM2 a cut type's part that does not fit begun all the same (AQ562, _put_part)", TNM,
    'if (!_fits(writer, type, operand))', 'if (!_fits(writer, type, operand) && !writer->kept)', suite_name='semantic')
row("TNM3 a cut list goes on past its first part that does not fit (AQ562, _put_cut)", TNM,
    'step = !whole && piece.list_ends != 0 ? piece.list_ends : step + 1;', 'step = !whole && piece.list_ends == UINT32_MAX ? piece.list_ends : step + 1;', suite_name='semantic')
row("TNM4 the same of an instance's arguments (AQ562, _put_instance)", TNM,
    'more = _put_part(writer, arguments.data[index], false);', 'more = _put_part(writer, arguments.data[index], false) || writer->kept;', suite_name='semantic')
row("TNM5 a cut instance's arguments ended at a comma inside one (AQ562, _put_cut_name)", TNM,
    'if (open == 0 && (byte == \',\' || byte == \']\'))', 'if (byte == \',\' || (open == 0 && byte == \']\'))', suite_name='semantic')
row("TNM6 a fix that writes a cut type (AQ562, type_name_fits)", TNM,
    '*fits = _fits(&writer, type, false);', '*fits = _fits(&writer, type, false) || writer.kept;', suite_name='semantic')
row("TNM7 an instance's name charged nothing (AQ562, _instance_admitted)", 'pyco-script/src/semantic/generics.cpp',
    'checker->instance_bytes += source + name;', 'checker->instance_bytes += source + name * 0;', suite_name='semantic')
row("TNM8 an interface of another module written without its path (AQ573, _definition_of)", TNM,
    '                return interface_symbol(table, type);', '                return interface_symbol(table, type) * 0;', suite_name='semantic')
row("DA35 a written type of another module without its path (AQ169)", TNM, 'return module != 0 ? core::at(', 'return module != 0 && !writer->kept ? core::at(', rewritten=True)
row("EVW21 a result inside another type written without its parentheses (AQ536, _open)", TNM,
    'bool grouped = operand && kind_of(writer->table, type) == type_kind_t::result;\n            _put(writer', 'bool grouped = operand && !writer->kept && kind_of(writer->table, type) == type_kind_t::result;\n            _put(writer', suite_name='semantic', rewritten=True)
row("GF2 E9924 never charged (R12)", 'pyco-script/src/semantic/generics.cpp',
    'uint64_t left = checker->instance_budget - checker->instance_bytes;', 'uint64_t left = checker->instance_budget;\n            checker->instance_bytes = 0;', rewritten=True)
row("NFR2 E0802's fallback a result's default (_valued)", 'pyco-script/src/semantic/expressions.cpp',
    'if (kind_of(types, value) == type_kind_t::results || is_result(types, value) || !_type_name_fits(checker, value))', 'if (kind_of(types, value) == type_kind_t::results || !_type_name_fits(checker, value))', rewritten=True)
row("NFR3 E0905's assignment reading a result's default (_compound_on_map)", 'pyco-script/src/semantic/bodies.cpp',
    'if (is_result(types, type) || !_type_name_fits(checker, type))', 'if (!_type_name_fits(checker, type))', rewritten=True)
RETIRED["EVW22"] = "moot: one routine writes a type for a text form and a diagnostic since 05-1-2 (type_names.cpp), EVW21 its row"

row("TNM9 a type written with its walk's stack on the table's allocator (_append_type)", 'pyco-script/src/semantic/type_names.cpp',
    "{.allocator = out->bytes.allocator};\n            _type_writer_t writer = {.out = out, .table = table,", "{.allocator = table->allocator};\n            _type_writer_t writer = {.out = out, .table = table,", suite_name='semantic')
# ---- the room past an array's count and a map's empty slots, poisoned (AQ592) ----
CNT = 'pyco-script/src/core/containers.h'
row("RMC1 an array's room past its count left open (_close_room)", CNT,
    "poison(array->data + open, sizeof(T) * (static_cast<size_t>(array->capacity) - open));", "poison(array->data + open, sizeof(T) * 0);", suite_name='core', preset='sanitize')
row("RMC2 the same, held by the read planted past a count alone", CNT,
    "poison(array->data + open, sizeof(T) * (static_cast<size_t>(array->capacity) - open));", "poison(array->data + open, sizeof(T) * 0);", suite_name='core', preset='sanitize', ctest='pyco-script-a-read-past-an-arrays-count-is-stopped-on')
row("RMC3 the room closed as its reallocation copies it (_set_capacity)", CNT,
    "unpoison(array->data, old_bytes); // the reallocation copies the room whole", "unpoison(array->data, old_bytes * 0);", suite_name='core', preset='sanitize')
row("RMC4 an array's room given back closed (destroy)", CNT,
    "unpoison(array->data, sizeof(T) * array->capacity); // the allocator has the block back open (AQ592)", "unpoison(array->data, sizeof(T) * 0);", suite_name='core', preset='sanitize')
row("RMC5 the slot at the count left closed for the push that writes it (_grow_by_one)", CNT,
    "unpoison(array->data + array->count, sizeof(T)); // the caller writes it, then counts it", "unpoison(array->data + array->count, 0);", suite_name='core', preset='sanitize')
row("RMC6 room asked for within the array's left closed (_moved)", CNT,
    "                if (open < end)\n", "                if (open < end && false)\n", suite_name='core', preset='sanitize')
row("RMC7 a map's empty slots left open by a move, a removal and a clear (_close_slot)", CNT,
    "poison(&map->_keys[slot], sizeof(K));\n            poison(&map->_values[slot], sizeof(V));", "poison(&map->_keys[slot], 0);\n            poison(&map->_values[slot], 0);", suite_name='core', preset='sanitize')
row("RMC8 a map's new slots left open by its growth (_rehash)", CNT,
    "poison(block + keys_offset, size - keys_offset); // every slot is empty, `_place` opening each it fills", "poison(block + keys_offset, 0);", suite_name='core', preset='sanitize')
row("RMC9 a map's slots given back closed (destroy)", CNT,
    "                unpoison(map->_hashes, size);\n#endif\n                free(map->allocator, map->_hashes, size, _block_alignment<K, V>());", "                unpoison(map->_hashes, 0);\n#endif\n                free(map->allocator, map->_hashes, size, _block_alignment<K, V>());", suite_name='core', preset='sanitize')
row("RMC10 all the room opened again at each room asked for (_moved)", CNT,
    "uint32_t open = array->count > array->_reserved ? array->count : array->_reserved;\n                uint32_t end", "uint32_t open = 0;\n                uint32_t end", flagged=True, suite_name='ir', preset='sanitize')
row("MOV3 room asked for moves the elements all the same (_moved)", CNT,
    "if (asked && count > array->_reserved)", "if (asked && count > array->_reserved && count > array->capacity)", suite_name='core', preset='sanitize', rewritten=True)
# ---- the diagnostics' text, bounded, and the check that ends with it (AQ595) ----
LST = 'pyco-script/src/diagnostics/list.cpp'
row("TXL1 a message's bytes left out of the list's text (AQ595, _format)", LST,
    "list->_text_length += length;", "list->_text_length += 0;", suite_name='diagnostics')
row("TXL2 a label's, a note's, a fix's and a replacement's left out (AQ595, _copy)", LST,
    "list->_text_length += text.length;", "list->_text_length += 0;", suite_name='diagnostics')
row("TXL3 a refused part's bytes left in it (AQ595, _taken_back)", LST,
    "            list->_text_length = length;\n            list->_out_of_memory = true;", "            list->_text_length = length > list->_text_length ? length : list->_text_length;\n            list->_out_of_memory = true;", suite_name='diagnostics')
row("TXL4 an error a closed list drops not counted (AQ595, errors_reported)", LST,
    "list->_errors += code_severity(code) == severity_t::error ? 1 : 0;", "list->_errors += code_severity(code) == severity_t::error && !list->_closed ? 1 : 0;", suite_name='diagnostics')
END = 'pyco-script/src/semantic/declarations.cpp'
row("TXL5 the check goes on past a closed list (AQ595, _ended)", END,
    "if (!checker->refused && diagnostics::closed(shown))", "if (!checker->refused && diagnostics::closed(shown) && false)")
row("TXL6 a refusal after the list closed taken for its end (AQ595, _refused)", END,
    "            checker->refused = true;\n            checker->ended = false;", "            checker->refused = true;")
row("N25 a warning past the limit made E9905", LST,
    "                if (list->_closed || code_severity(code) != severity_t::error)", "                if (list->_closed)", suite_name="diagnostics", rewritten=True)
row("N26 an error past the limit dropped, no E9905", LST,
    "                if (list->_closed || code_severity(code) != severity_t::error)", "                if (list->_closed || counted || code_severity(code) != severity_t::error)", suite_name="diagnostics", rewritten=True)
row("N25s a warning past the limit made E9905, the semantic suite", LST,
    "                if (list->_closed || code_severity(code) != severity_t::error)", "                if (list->_closed)", rewritten=True)
# ---- a filled array under a listed one (AQ597) ----
row("HFL1 a listed fixed array's elements not looked into for a filled one (AQ597, _holds_filled)", 'pyco-script/src/ir/builder.cpp',
    "            else if (past && _uniform_scalars(builder, value, type, &bits))\n            {\n                filled = true;\n            }",
    "            else if (past)\n            {\n                filled = _uniform_scalars(builder, value, type, &bits);\n            }", suite_name='ir')
# ---- 05-1's rows no case caught at their first trial (2026-12-24): the others by a case, NDF16 by a chain more ----
RETIRED["NDF2"] = "moot: the need it put out is gone, since a default's parts are its node's dependencies, by type where its type names an instance: over the semantic and spec suites and 2,000 generated programs the need resolved none, and the 1,183 programs in which it met a part still visited are E0210's cycles, the same to the byte without it"
RETIRED["NDF15"] = "never caught: a use that reads such an alias as an instance marks its node by its own type too, a postfix or a literal by its operand's layout"
row("NDF4 no sweep of the instances nothing needed (AQ540, _declare)", 'pyco-script/src/semantic/declarations.cpp',
    '            _instances_defaulted(checker);\n', '            if (checker->refused)\n            {\n                _instances_defaulted(checker);\n            }\n', suite_name='codegen', rewritten=True, flagged=True)
# ---- the refusal sweep's programs (AQ603): LRF4's catch is an assert's stop, the path read past its steps ----
row("LRF4 a receiver's path counts the step refused its place (AQ588, _held_receiver)", 'pyco-script/src/semantic/semantic_calls.cpp',
    _HELD_RECEIVER + _HELD_STEP, _HELD_RECEIVER + _HELD_STEP_LOST, rewritten=True, flagged=True)
# ---- the compile-time list's tool (AQ596) ----
row("CTL1 any directive accepted in the counting allocator's block (AQ596)", LINES,
    "[b for b in text if b.startswith('#')] in ([], COUNTING_DIRECTIVES)", "[b for b in text if b.startswith('#')] is not None", suite_name='runner', ctest=LINES_SELF_TEST)

# ---- the launcher that a program missing leaves clean (AQ598) ----
row("LCH1 a run's folder left when its program could not be copied (pyco_script_lldb_run)", 'cmake/pyco_script_lldb.cmake',
    '            file(REMOVE_RECURSE "${own}") # else every later check of what a run left finds it (AQ598)\n', '', suite_name='runner', ctest='pyco-script-launcher-ends-as-its-program-did')

# ---- an arm's binding in a length or a constant written inside the arm (AQ602) ----
row("ARC1 an arm's binding a constant for a length or a constant inside the arm (AQ602, _outside_constant)", 'pyco-script/src/semantic/declarations.cpp',
    'for (uint32_t index = checker->arms_from; index < checker->arms_own; index++)', 'for (uint32_t index = checker->arms_own; index < checker->arms_own; index++)', suite_name='semantic')
row("ARC2 a length no constant of its own inside an arm (AQ602, _length_operand)", 'pyco-script/src/semantic/constants.cpp',
    'checker->arms_own = checker->arm_bindings.count; // an arm around it', 'checker->arms_own = arms_own; // an arm around it', suite_name='semantic')
row("ARC3 an arm's binding hidden from a constant or a length written inside the arm (AQ602, _check_node)", 'pyco-script/src/semantic/constants.cpp',
    'checker->arms_from = local ? arms_from : checker->arm_bindings.count;', 'checker->arms_from = checker->arm_bindings.count;', suite_name='semantic')
row("ARC4 an arm's binding seen in a body checked at a need inside the arm (AQ602, _check_node)", 'pyco-script/src/semantic/constants.cpp',
    'checker->arms_from = local ? arms_from : checker->arm_bindings.count;', 'checker->arms_from = arms_from;', suite_name='semantic')
row("ARC5 an inline function's copy of a binding read for the binding in a constant of its own (AQ602, _lookup)", 'pyco-script/src/semantic/declarations.cpp',
    'if (own._value != 0 && !(outside && _row(checker, own).kind == symbol_kind_t::capture))', 'if (own._value != 0)', suite_name='semantic')
# The same reversion, over the text AQ602 changed.
row("CX5 an inline function captures a run's binding (R23)", 'pyco-script/src/semantic/declarations.cpp',
    '                return outside || _row(checker, held.symbol).value._value != 0 || context.body == nullptr ? held.symbol : _arm_capture(checker, context.body, held.body, held.symbol);',
    '                return outside || _row(checker, held.symbol).value._value != 0 || context.body == nullptr || true ? held.symbol : _arm_capture(checker, context.body, held.body, held.symbol);',
    suite_name='semantic', rewritten=True)

# ---- two references into one array, apart by their places (AQ623) ----------------------------------------------------
BV2 = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
IV2 = 'pyco-script/src/ir/ir_verifier.cpp'
BL2 = 'pyco-script/src/ir/builder.cpp'
UNDER = '_under_t under = touch == _pin_touch_t::binds_mutable ? _under_t::read : touch == _pin_touch_t::writes || touch == _pin_touch_t::refers_mutable ? _under_t::either : _under_t::writable;'
row("PLC1 a further binding for writing refused under one (AQ623: the old rule)", BV2, UNDER, UNDER.replace('_under_t::read :', '_under_t::either :'), suite_name='bytecode')
row("PLC2 a binding for writing taken under a read pin (R43)", BV2, UNDER, UNDER.replace('_under_t::read :', '_under_t::writable :'), suite_name='bytecode')
row("PLC3 an element's place told apart by the mark of what bound it (AQ623's first condition)", BV2,
    '            return _intern_target(verifier, index, _ELEMENT_TARGET | node, _ELEMENT_TARGET | (outer ? _OUTER_WRITABLE : 0) | target, element_record, 0, full);',
    '            uint32_t marked = outer ? _place_node(verifier, _ELEMENT_TARGET | node, UINT32_MAX, verifier->place_nodes.data[node].record, true) : node;\n            return _intern_target(verifier, index, _ELEMENT_TARGET | marked, _ELEMENT_TARGET | (outer ? _OUTER_WRITABLE : 0) | target, element_record, 0, full);',
    suite_name='bytecode')
row("PLC4 an element's place told by the target it was bound in, so two bindings of one array are apart (AQ623)", BV2,
    '            return _intern_target(verifier, index, _ELEMENT_TARGET | node, _ELEMENT_TARGET | (outer ? _OUTER_WRITABLE : 0) | target, element_record, 0, full);',
    '            uint32_t own = _place_node(verifier, _ELEMENT_TARGET | node, target, verifier->place_nodes.data[node].record, true);\n            return _intern_target(verifier, index, _ELEMENT_TARGET | own, _ELEMENT_TARGET | (outer ? _OUTER_WRITABLE : 0) | target, element_record, 0, full);',
    suite_name='bytecode')
row("PLC5 a reading row's mark of the writable arrays past it not made (AQ623, _element_target)", BV2,
    'bool outer = !writable && _is_reached_writable(verifier, record, base) && _chain_next(verifier, record, target) != UINT32_MAX;',
    'bool outer = !writable && _is_reached_writable(verifier, record, base) && _chain_next(verifier, record, target) != UINT32_MAX && false;', suite_name='bytecode')
row("PLC6 the mark not carried past the array it was made at (AQ623, _pin_past)", BV2,
    'return pin != _pin_t::read ? _pin_t::writable :', 'return pin == _pin_t::writable ? _pin_t::writable :', suite_name='bytecode')
row("PLC7 a read span of a writable place pinning all of its chain for reading (AQ623, _check_span_slots)", BV2,
    'making.writable ? _pin_t::writable : reached ? _pin_t::outer_writable : _pin_t::read;', 'making.writable ? _pin_t::writable : reached && false ? _pin_t::outer_writable : _pin_t::read;', suite_name='bytecode')
row("PLC8 a member call's receiver no place among its arguments' (AQ623's second condition)", BV2,
    '                if (member)\n                {\n                    writable[references] = writes_receiver ? 1 : 0;', '                if (member && false)\n                {\n                    writable[references] = writes_receiver ? 1 : 0;', suite_name='bytecode')
row("PLC9 a read argument's arrays all bound for reading, whatever its call's others bind (AQ623, _shared_writes)", BL2,
    'uint32_t outer = made.record && !made.writable ? _shared_writes(builder, deferred, made) : 0;', 'uint32_t outer = made.record && !made.writable && false ? _shared_writes(builder, deferred, made) : 0;', suite_name='vm')
row("PLCa a read argument's arrays bound for writing past those it shares (AQ623, _shared_writes)", BL2,
    '                most = shared > most ? shared : most;\n', '                most = shared > 0 ? read.end : most;\n', suite_name='vm')
row("PLI1 the IR's further binding for writing refused under one (AQ623: the old rule)", IV2,
    '(always || writable != (touch == touch_t::binds_mutable))', '(always || writable || touch == touch_t::binds_mutable)', suite_name='ir')
row("PLI2 a written reference inside a read one taken in the IR (AQ623, _check_call_places)", IV2,
    'if (written ? held.references > 1 : held.writable > 0)', 'if (written && held.references > 1)', suite_name='ir')
row("PLI3 two written references of one place taken in the IR (AQ623, _check_call_places)", IV2,
    'if (written ? held.references > 1 : held.writable > 0)', 'if (!written && held.writable > 0)', suite_name='ir')
row("PLI4 the elements of one array a place for each binding in the IR (AQ623, _slot_node)", IV2,
    '_place_node(verifier, places, node, _ELEMENTS, &node)', '_place_node(verifier, places, node, _ELEMENTS - 1 - asked, &node)', suite_name='ir')
row("PLI5 a made span a place of its own in the IR (AQ623, _slot_node)", IV2,
    'uint32_t from = element ? verifier->binding.data[asked] : places->made.data[asked];', 'uint32_t from = element ? verifier->binding.data[asked] : UINT32_MAX;', suite_name='ir')
row("PLI6 a call's reference counted at its own place alone in the IR (AQ623, _check_call_places)", IV2,
    'above = places.nodes.data[above].parent)', 'above = 0)', suite_name='ir')
row("PLI7 a span's slot made by two instructions taken in the IR (AQ623, _check_call_places)", IV2,
    'kept = places.made.data[slot] == UINT32_MAX || _fail(', 'kept = places.made.data[slot] == UINT32_MAX || true || _fail(', suite_name='ir')
row("PLI8 a function value's captures no place its call refers to in the IR (AQ623, _check_call_places)", IV2,
    "(made.opcode != opcode_t::function_make || made.access_count != 2))", "(made.opcode != opcode_t::function_make || made.access_count != 2 || true))", suite_name='ir')
row("PLI9 a record passed by value beside its own place written taken in the IR (AQ623, _check_call_places)", IV2,
    "                    bool written = touch == touch_t::refers_mutable || touch == touch_t::writes;\n                    const access_t &access", "                    bool written = touch == touch_t::refers_mutable || touch == touch_t::writes;\n                    if (!written && touch != touch_t::refers)\n                    {\n                        continue;\n                    }\n                    const access_t &access", suite_name='ir')
row("PLF1 the fuzz's kind 11 expecting the places' refusal of an array beside its element (AQ623)", 'tests/spec/bytecode_fuzz.cpp',
    'kind == 13 ? bytecode::rule_t::argument_overlap', 'kind == 11 || kind == 13 ? bytecode::rule_t::argument_overlap', suite_name='spec')
EV2 = 'tests/evaluator/evaluator.cpp'
row("EVA1 the evaluator asking nothing of a call's arguments' bytes (AQ623)", EV2, '_assumed(&machine, assumption_t::memory, _are_apart(&machine))', '_assumed(&machine, assumption_t::memory, _are_apart(&machine) || true)', suite_name='bytecode')
row("EVA2 a span's argument asked by its slot alone (AQ623)", EV2, 'if (held && machine.spans.data[made].length > 0 && !core::push(&machine.taken,', 'if (held && machine.spans.data[made].length > 0 && viewed == nullptr && !core::push(&machine.taken,', suite_name='bytecode')
row("EVA3 a member call's interface slot asked by nothing (AQ623)", EV2, 'if (info.format == format_t::member_call &&\n                        !core::push(&machine.taken,', 'if (info.format == format_t::member_call && instruction.a > 255 &&\n                        !core::push(&machine.taken,', suite_name='bytecode')
row("EVA4 the evaluator's arguments apart when one of a pair alone is written (AQ623)", EV2, 'for (uint32_t two = 0; written.writes && two < machine->taken.count; two++)', 'for (uint32_t two = 0; written.writes && two < one; two++)', suite_name='bytecode')
row("PLF2 an overlap found and taken, which the evaluator's bytes then break (AQ623)", BV2, '                if (overlap)\n                {\n                    return _rejected(verifier, rule_t::argument_overlap', '                if (overlap && false)\n                {\n                    return _rejected(verifier, rule_t::argument_overlap', suite_name='bytecode')
# The same reversions, over the text AQ623 changed.
row('RX7 a writable pin allowing a copy and a pass by `&` (06-3, R43)', IV2, '(always || writable != (touch == touch_t::binds_mutable))', '(always || (!writable && touch == touch_t::binds_mutable))', suite_name='ir', rewritten=True)
row('RX8 a read pin refusing a copy and a pass by `&` (06-3, R43)', IV2, '(always || writable != (touch == touch_t::binds_mutable))', '(always || !writable || touch != touch_t::binds_mutable)', suite_name='ir', rewritten=True)
row("RX11 a pin's chain stopped at its first place (06-3)", IV2, 'bound = function->slots.data[place.slot].kind == slot_kind_t::element ? place.slot : 0;', 'bound = 0;', suite_name='ir', rewritten=True)
row("RX58 a copy refused under a read pin too (R43)", BV2, UNDER, UNDER.replace('_under_t::either : _under_t::writable;', '_under_t::either : _under_t::either;'), suite_name='bytecode', rewritten=True)
row("RX59 a call's overlapping reference arguments taken (R43.3)", BV2, '                *overlap = _meets_pin(verifier, record, place.root, place.offset, place.size, writable[counted] != 0 ? _under_t::either : _under_t::writable);',
    '                *overlap = false && _meets_pin(verifier, record, place.root, place.offset, place.size, writable[counted] != 0 ? _under_t::either : _under_t::writable);', flagged=True, suite_name='bytecode', rewritten=True)
row("RX60 an element reference pinning nothing past itself (R43)", BV2, '            return base != _CONSTANT_SLOT && (base & _ELEMENT_TARGET) != 0 ? base & ~(_ELEMENT_TARGET | _OUTER_WRITABLE) : UINT32_MAX;',
    '            return base == UINT32_MAX ? base : UINT32_MAX;', suite_name='bytecode', rewritten=True)
row("RX70 a register's old pins never lowered (R43 counts)", BV2, 'kept = _raise(verifier, record, _chain_next(verifier, record, lowered[at].target), lowered[at].pin, -1);', 'kept = _raise(verifier, record, _chain_next(verifier, record, lowered[at].target), lowered[at].pin, 0);',
    flagged=True, suite_name='bytecode', rewritten=True)
row("RX73 a writable pin raised as a read one (R43 counts)", BV2, 'return target == UINT32_MAX || _raise(verifier, record, _chain_next(verifier, record, target), pin, 1);',
    'return target == UINT32_MAX || _raise(verifier, record, _chain_next(verifier, record, target), pin == _pin_t::writable ? _pin_t::read : pin, 1);', flagged=True, suite_name='bytecode', rewritten=True)
row("RX75 a pin never carried past its chain's first place (R43 counts)", BV2, '                if (past == past_was)\n', '                if (past == past_was || pinned != UINT32_MAX)\n', flagged=True, suite_name='bytecode', rewritten=True)
row("RX80 a call's arguments' places never taken off (R43.3)", BV2, 'kept = _place_of(verifier, record, targets[at]).root == _CONSTANT_SLOT || _count_place(verifier, record, targets[at], writable[at] != 0 ? 0 : -1, writable[at] != 0 ? -1 : 0);',
    'kept = _place_of(verifier, record, targets[at]).root == _CONSTANT_SLOT || _count_place(verifier, record, targets[at], 0, 0);', flagged=True, suite_name='bytecode', rewritten=True)
RETIRED["RX81"] = "moot since AQ623: a call's arguments are asked by their own places, and no last place is kept"
row("RX83 the pins' index never emptied between functions (AQ216)", BV2, '            _audit_nothing_counted(verifier);\n            core::clear(&verifier->place_nodes);\n            core::clear(&verifier->place_index);\n            core::clear(&verifier->pin_counts);',
    '            PYCO_SCRIPT_UNUSED(&_audit_nothing_counted);', flagged=True, suite_name='bytecode', rewritten=True,
    also=[(BV2, '            for (uint32_t register_index = 0; register_index < frame_size && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_pin, register_index, UINT32_MAX,',
           '            for (uint32_t register_index = 0; register_index < 0 && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_pin, register_index, UINT32_MAX,'),
          (BV2, '            _audit_nothing_counted(verifier);\n            return !verifier->refused;', '            return !verifier->refused;')])
row("RX84 the pins' walk ending with its registers' chains counted (AQ216)", BV2, '            for (uint32_t register_index = 0; register_index < frame_size && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_pin, register_index, UINT32_MAX,',
    '            for (uint32_t register_index = 0; register_index < 0 && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_pin, register_index, UINT32_MAX,', flagged=True, suite_name='bytecode', rewritten=True)
row("MSA2 its own pin met by the asking (AQ624, _source_meets)", BV2,
    '            if (!_pin_span(verifier, record, made[which], -1))\n            {\n                return false;\n            }\n            _under_t under = writable ? _under_t::either : _under_t::writable;\n            *meets = _meets_pin(verifier, record, place.root, place.offset, place.size, under);\n',
    '            _under_t under = writable ? _under_t::either : _under_t::writable;\n            *meets = _meets_pin(verifier, record, place.root, place.offset, place.size, under);\n            if (!_pin_span(verifier, record, made[which], -1))\n            {\n                return false;\n            }\n',
    flagged=True, suite_name='bytecode', rewritten=True)
row("MSA3 a written span's source asked as a read one's (AQ624, _source_meets)", BV2, '            _under_t under = writable ? _under_t::either : _under_t::writable;\n            *meets', '            _under_t under = writable && false ? _under_t::either : _under_t::writable;\n            *meets',
    suite_name='bytecode', rewritten=True)

# ---- a type that holds itself, its text from any type of its cycle (AQ625) -------------------------------------------
BL5 = 'pyco-script/src/ir/builder.cpp'
ST5 = 'pyco-script/src/codegen/structures.cpp'
row("TXC1 a distinct type's base left as it was made when its cycle was entered at it (AQ625, _text_type)", BL5, '                (filled.child == _TEXT_BASE ? holder.base : ir->text_children.data[holder.first_child + filled.child].text_type) = held;\n',
    '                if (filled.child != _TEXT_BASE)\n                {\n                    ir->text_children.data[holder.first_child + filled.child].text_type = held;\n                }\n', suite_name='vm')
row("TXC2 a child open but an array's element or a map's value held to be no type's (AQ625: the old assert)", BL5, '        return kind == text_kind_t::array || (kind == text_kind_t::map && at == 1) || kind == text_kind_t::fixed || kind == text_kind_t::optional || kind == text_kind_t::structure || kind == text_kind_t::payload ||\n                   kind == text_kind_t::distinct;',
    '        return kind == text_kind_t::array || (kind == text_kind_t::map && at == 1);', flagged=True, suite_name='vm')
row("TXC3 the forms' walk unbounded, so a text type waiting on itself never ends (AQ625, _wait_on)", ST5, 'if (state->text_stack.count > 2 * state->ir->text_types.count)', 'if (state->text_stack.count > 2 * state->ir->text_types.count && false)', suite_name='codegen')
row("TXC4 a child met open filled in for an array and a map alone (06 R25, AQ625)", BL5, '                        _push(builder, fills, _text_fill_t{.index = ir->text_types.count, .child = made.kind == text_kind_t::distinct ? _TEXT_BASE : at, .held = _text_child_item(builder, item, at)});\n',
    '                        if (made.kind == text_kind_t::array || made.kind == text_kind_t::map)\n                        {\n                            _push(builder, fills, _text_fill_t{.index = ir->text_types.count, .child = made.kind == text_kind_t::distinct ? _TEXT_BASE : at, .held = _text_child_item(builder, item, at)});\n                        }\n', suite_name='vm')

# ---- a generic's body checked as its instances are: a call's arguments (AQ611), a conversion (AQ609) -----------------
SC5 = 'pyco-script/src/semantic/semantic_calls.cpp'
SG5 = 'pyco-script/src/semantic/generics.cpp'
OPEN5 = '_names_open(checker, generic, {.data = bound.data, .count = bound.count}, pattern)'
row("GCA1 a literal given to a type of the caller's own parameter checked with no type (AQ611)", SC5, OPEN5 + ' && !written_signature ? TYPE_NONE : substituted', '(' + OPEN5 + ' || mentions_parameter(types, substituted)) && !written_signature ? TYPE_NONE : substituted', suite_name='semantic')
row("GCA2 a built-in given for a type of the caller's own parameter chosen as if it were open (AQ611)", SC5, 'if (' + OPEN5 + ' && is_signature(types, substituted)', 'if ((' + OPEN5 + ' || mentions_parameter(types, substituted)) && is_signature(types, substituted)', suite_name='semantic')
row("GCA3 a built-in's form not asked for at the caller's own parameter (AQ611)", SC5, 'parameter_type(types, pattern, parameter));\n                        if (ready', 'parameter_type(types, pattern, parameter)) && !mentions_parameter(types, taken);\n                        if (ready', suite_name='semantic')
row("GCA4 an argument of a type of the caller's own parameter left unchecked (AQ611, the fault itself)", SC5, 'if (' + OPEN5 + ')\n                {\n                    continue; // E1401, below', 'if (' + OPEN5 + ' || mentions_parameter(types, substituted))\n                {\n                    continue; // E1401, below', suite_name='semantic')
row("GCA5 no built-in's form of a type parameter under `numeric` (AQ611)", SC5, 'is_parameter(types, given) ? _parameter_has(checker, given, CONSTRAINT_NUMERIC)', 'is_parameter(types, given) ? _parameter_has(checker, given, CONSTRAINT_NUMERIC) && false', suite_name='semantic')
row("GCA6 a built-in's form of a type parameter under any constraint (AQ611)", SC5, 'is_parameter(types, given) ? _parameter_has(checker, given, CONSTRAINT_NUMERIC)', 'is_parameter(types, given) ? _parameter_has(checker, given, CONSTRAINT_NUMERIC) || true', suite_name='semantic')
row("GCA7 a parameter open though the call has given it its type (AQ611, _names_open)", SG5, 'return place >= bound.count || same(bound.data[place], TYPE_NONE);', 'return place >= bound.count || same(bound.data[place], TYPE_NONE) || mentions_parameter(types, bound.data[place]);', suite_name='semantic')
row("GCA8 an instance's open argument unseen (AQ611, _names_open)", SG5, 'open = _names_open(checker, generic, bound, each.data[index]);', 'open = _names_open(checker, generic, bound, each.data[index]) && false;', suite_name='semantic')
row("GCA9 a signature's open parameter unseen (AQ611, _names_open)", SG5, 'open = _names_open(checker, generic, bound, parameter_type(types, type, index));', 'open = _names_open(checker, generic, bound, parameter_type(types, type, index)) && false;', suite_name='semantic')
row("GCAa an array's open element unseen (AQ611, _names_open)", SG5, 'return _names_open(checker, generic, bound, array_element(types, type));', 'return _names_open(checker, generic, bound, array_element(types, type)) && false;', suite_name='semantic')
row("GCAb a map's open value unseen (AQ611, _names_open)", SG5, 'map_key(types, type)) || _names_open(checker, generic, bound, map_value(types, type));', 'map_key(types, type)) || (_names_open(checker, generic, bound, map_value(types, type)) && false);', suite_name='semantic')
row("GCV1 a type that only mentions a `T` with no conversion (AQ609)", SC5, 'if ((is_parameter(&checker->model->types, operand.type) || is_parameter(&checker->model->types, target)) && !same(operand.type, target))', 'if ((mentions_parameter(&checker->model->types, operand.type) || mentions_parameter(&checker->model->types, target)) && !same(operand.type, target))', suite_name='semantic')
row("GCV2 a `T` given to a built-in conversion no E1404 (AQ609, 03 R4)", SC5, 'if (built_in != built_in_t::checked_convert && (is_parameter(', 'if (built_in != built_in_t::checked_convert && false && (is_parameter(', suite_name='semantic')

# ---- `?.` to a container's methods (AQ614), and a failed call's arguments (AQ627) ------------------------------------
SH5 = 'pyco-script/src/semantic/semantic.h'
STEP5 = '                if (_map_index_suffix(checker, context, node, index) != 0)\n                {\n                    _written_through_map(checker, call);'
row("CST2 an array's writing method taken through a map's value (AQ614, _array_method)", SC5, '            uint32_t serial = 0;\n            uint32_t first_held = checker->held.count;\n            uint32_t first_field = checker->held_fields.count;\n            bool failed = false;\n            if (writes_receiver(resolution))\n            {\n                variable = _prefix_variable(checker, context, node, index);\n' + STEP5,
    '            uint32_t serial = 0;\n            uint32_t first_held = checker->held.count;\n            uint32_t first_field = checker->held_fields.count;\n            bool failed = false;\n            if (writes_receiver(resolution))\n            {\n                variable = _prefix_variable(checker, context, node, index);\n' + STEP5.replace('!= 0)', '!= 0 && false)'), suite_name='semantic')
row("CST3 a map's writing method taken through a map's value (AQ614, _map_method)", SC5, '            symbol_t variable = {0};\n            uint32_t first_held = checker->held.count;\n            uint32_t first_field = checker->held_fields.count;\n            bool failed = false;\n            if (writes_receiver(resolution))\n            {\n                variable = _prefix_variable(checker, context, node, index);\n' + STEP5,
    '            symbol_t variable = {0};\n            uint32_t first_held = checker->held.count;\n            uint32_t first_field = checker->held_fields.count;\n            bool failed = false;\n            if (writes_receiver(resolution))\n            {\n                variable = _prefix_variable(checker, context, node, index);\n' + STEP5.replace('!= 0)', '!= 0 && false)'), suite_name='semantic')
row("CST4 `sort_by` no method that writes (AQ614, writes_receiver)", SH5, '            case resolution_t::array_sort_by:\n            case resolution_t::array_swap:', '            case resolution_t::array_swap:', suite_name='semantic')
row("CST5 a writing step's value never written back (AQ614, U4)", BL5, 'if (mutating && !_stopped(builder))\n', 'if (mutating && !_stopped(builder) && false)\n', suite_name='vm')
row("CST6 a container's writing step behind an index on a copy (AQ614, AQ617)", BL5, 'bool writes = (semantic::writes_receiver(called_first) || (', 'bool writes = ((semantic::writes_receiver(called_first) && false) || (', suite_name='vm')
row("CST9 an array's step behind an index taken for the array's own path (AQ614, _array_method)", BL5, "// argument's is.\n            bool through = receiver.slot == 0 && _element_path", "// argument's is.\n            bool through = _element_path", flagged=True, suite_name='vm')
row("CSTa a map's step behind an index taken for the map's own path (AQ614, _map_method)", BL5, 'bool writes = semantic::writes_receiver(resolution);\n            bool through = receiver.slot == 0 && _element_path', 'bool writes = semantic::writes_receiver(resolution);\n            bool through = _element_path', flagged=True, suite_name='vm')
row("ABL1 an inline function given to a call in error blamed for its place (AQ627)", 'pyco-script/src/semantic/expressions.cpp', 'is_signature(&checker->model->types, expected) || same(expected, TYPE_ERROR));', 'is_signature(&checker->model->types, expected));', suite_name='semantic')
row("ABL2 the arguments past an error judged against no type (AQ627, _suffix_parts)", SC5, 'marked ? syntax::child(context.tree, argument, 0) : argument, TYPE_ERROR);', 'marked ? syntax::child(context.tree, argument, 0) : argument, TYPE_NONE);', suite_name='semantic')
# The same reversions, over the text AQ614 changed.
row("AM5 a fixed array given `insert` (E0604)", SC5, '{"insert", resolution_t::array_insert, 2, false}', '{"insert", resolution_t::array_insert, 2, true}', suite_name='semantic', rewritten=True)
row("IF210 a built-in method's `mutable` unmatched (R16)", SC5, '            if (row == nullptr || ((wanted.flags & SYMBOL_MUTABLE) != 0) != writes_receiver(row->resolution) || parameter_count(types, wanted.type) != row->parameter_count)',
    '            if (row == nullptr || parameter_count(types, wanted.type) != row->parameter_count)', suite_name='semantic', rewritten=True)
row("OST1 a `?.` step's mutable method given a copy of an element's optional (AQ617, _optional_steps)", BL5, 'semantic::SYMBOL_MUTABLE) != 0)) && _element_path(builder, node, first);', 'semantic::SYMBOL_MUTABLE) != 0)) && _element_path(builder, node, first) && false;', suite_name='vm', rewritten=True)
row("RX43 an array method's element receiver bound before its arguments (AQ207)", BL5,
    "            if (through)\n            {\n                place = _bound_receiver(builder, node, end - 2, first_index, writes);\n            }\n            return _method_operation(builder, resolution, array, place, operands, destination, made, range);",
    "            if (through && false)\n            {\n                place = _bound_receiver(builder, node, end - 2, first_index, writes);\n            }\n            return _method_operation(builder, resolution, array, place, operands, destination, made, range);",
    also=((BL5, "            _place_t place = receiver.slot != 0 ? receiver : through ? _no_place(builder) : _prefix_place(builder, node, end - 2, array);",
           "            _place_t place = receiver.slot != 0 ? receiver : through ? _written_place(builder, node, end - 2, builder->deferred_indexes.data + first_index, writes) : _prefix_place(builder, node, end - 2, array);"),),
    suite_name='vm', rewritten=True)

# ---- AQ622, AQ628: a function's places for E9917, its slots and its references' targets, by the verifier's key ----
CGA = "pyco-script/src/codegen/allocation.cpp"
CGG = "pyco-script/src/codegen/codegen.cpp"
CGS = "pyco-script/src/codegen/structures.cpp"
row("SQ4 E9917 at SLOTS_MAXIMUM, not past it", CGA,
    "state->targets.count > state->slots_maximum;", "state->targets.count >= state->slots_maximum;", suite_name="codegen", rewritten=True)
row("SQ5 E9917's count without the references' targets", CGA,
    "state->slots_past = static_cast<uint64_t>(made) + state->targets.count > state->slots_maximum;",
    "state->slots_past = static_cast<uint64_t>(made) > state->slots_maximum;", suite_name="codegen", rewritten=True)
row("PCN1 a record counted once for a slot, whatever its offset (AQ622, _intern_target)", CGA,
    "uint64_t key = static_cast<uint64_t>(base) << 32 | offset;", "uint64_t key = static_cast<uint64_t>(base) << 32 | (offset & 0);", suite_name="codegen")
row("PCN2 a parameter's fields read before its record is made (AQ622, _place_of)", CGA,
    "            if (!_record_of(state, slot.type, &root))\n", "            if (state->slot_cell.data[taken.slot] != _NONE && !_record_of(state, slot.type, &root))\n", suite_name="codegen")
row("PCN3 an inline function's captures' slot not counted (AQ622, _frame_slots)", CGA,
    "uint32_t made = frames + parameters + results + captures;", "uint32_t made = frames + parameters + results + 0 * captures;", suite_name="spec")
row("PCN4 a place within an optional counted as one with its place read (AQ622, _place_of)", CGA,
    "(within && place->writable) ? _WITHIN_OPTIONAL : 0;", "(within && place->writable) ? 0 * _WITHIN_OPTIONAL : 0;", suite_name="spec")
row("PCN5 an element read in another element's reached for writing counted as one with its place written (AQ622, _enter_element)", CGA,
    "(outer ? _OUTER_WRITABLE : 0)", "(outer ? 0 * _OUTER_WRITABLE : 0)", suite_name="spec")
row("PCN6 a span's scalar element not counted (AQ622, _count_targets)", CGA,
    "bool scalar = access == 0 && (row.opcode", "bool scalar = access != 0 && (row.opcode", suite_name="spec")
row("PCN7 a constant read in place not counted (AQ622, _place_of)", CGA,
    "return _intern_target(state, slots, _CONSTANT_BASE, 0, root, place);", "return true;", suite_name="spec")
row("PCN9 one place for the elements of every container (AQ622, _enter_element)", CGA,
    "(outer ? _OUTER_WRITABLE : 0) | place->target, 0, record, place);", "(outer ? _OUTER_WRITABLE : 0) | (place->target & 0), 0, record, place);", suite_name="codegen")
row("PCNa a step said to enter an optional its path enters later (AQ622, _field_step)", CGS,
    "            return within;\n", "            return within || entered;\n", suite_name="spec")
row("PCNb the form as built generated with its constants read in place, past a limit it fits (AQ628, generate)", CGG,
    "result = _one_function(&real, &options.unoptimized.data[index], index, registry, diagnostics, true, true);",
    "result = _one_function(&real, &options.unoptimized.data[index], index, registry, diagnostics);", suite_name="spec")

# ---- AQ629: a reference within an optional pins as its optional was reached ----
BCV = "pyco-script/src/bytecode/bytecode_verifier.cpp"
row("MPN1 a reference within an optional pins its array for reading (AQ629, _pin_of)", BCV,
    "return _is_reached_writable(verifier, record, state) ? _pin_t::writable", "return _is_mutable(state) ? _pin_t::writable", suite_name="bytecode")
row("MPN2 an element bound for reading there pins the arrays past its own for reading (AQ629, _element_target)", BCV,
    "bool outer = !writable && _is_reached_writable(verifier, record, base)", "bool outer = !writable && _is_mutable(base)", suite_name="bytecode")
row("MPN3 a span made for reading there pins them for reading (AQ629)", BCV,
    "making.source != UINT32_MAX && _is_reached_writable(verifier, record, frame[instruction.b])", "making.source != UINT32_MAX && _is_mutable(frame[instruction.b])", suite_name="bytecode")

# ---- AQ630: a hold binds for writing the arrays its path shares with a path its block writes ----
SMC = "pyco-script/src/semantic/semantic_calls.cpp"
row("HBW1 no index of a held path marked (AQ630, _loop_write)", SMC,
    "if (body.loop_steps.data[hold.first_step + step] == _ELEMENT_STEP)", "if (body.loop_steps.data[hold.first_step + step] == _ELEMENT_STEP && step == UINT32_MAX)", suite_name="ir")
row("HBW2 every index of it marked, past where a write leaves it (AQ630, _loop_write)", SMC,
    "hold.variable._value == variable._value ? _steps_shared(body, hold, body.loop_steps.data + first, count) : 0;",
    "hold.variable._value == variable._value ? (_steps_shared(body, hold, body.loop_steps.data + first, count) > 0 ? hold.step_count : 0) : 0;", suite_name="ir")
row("HBW3 a hold marked by a write of another variable (AQ630, _loop_write)", SMC,
    "hold.variable._value == variable._value ? _steps_shared(", "hold.variable._value != 0 ? _steps_shared(", suite_name="ir")
row("HBW4 the mark not read where the path is bound (AQ630, _written_place)", "pyco-script/src/ir/builder.cpp",
    "bool shared = arrays++ < outer || semantic::resolution_of(builder->model, builder->file, suffix) == semantic::resolution_t::held_beside_write;",
    "bool shared = arrays++ < outer;", suite_name="ir")
row("HBW5 a `&` loop's collection taken for a write beside an outer hold (AQ630, _for)", "pyco-script/src/semantic/bodies.cpp",
    "_loop_write(checker, context, subject, false);", "_loop_write(checker, context, subject, true);", suite_name="ir")
row("HBW6 a write no by-value loop over a span refuses (07 R24, _loop_write)", SMC,
    "            if (clash != nullptr)\n            {\n                _held_reported(checker, context, node, last, *clash);\n            }\n            for (",
    "            if (clash != nullptr && !shares)\n            {\n                _held_reported(checker, context, node, last, *clash);\n            }\n            for (", suite_name="semantic")
row("HBW7 a method's write told to no hold (AQ630, _method_call)", SMC,
    "                row.writes++;\n                _wrote_in_place(checker, context, node, variable);\n            }\n            _receiver_path_t",
    "                row.writes++;\n            }\n            _receiver_path_t", suite_name="ir")
row("HBW8 a `&` loop over a span inside a by-value one allowed (07 R24, _for)", "pyco-script/src/semantic/bodies.cpp",
    "                if (!writable)\n                {\n                    _loop_write(", "                if (!writable && names == UINT32_MAX)\n                {\n                    _loop_write(", suite_name="semantic")

# ---- the places family (006/05, generator.md): what its census fails on, and that its values are judged ----
GEN = "tests/generator/generator.cpp"
_DRAWN = "                    uint32_t place = _below(state, PLACE_COUNT);\n                    uint32_t use = _below(state, USE_COUNT);\n"
_DRAWN_AGAIN = "                        place = _below(state, PLACE_COUNT);\n                        use = _below(state, USE_COUNT);\n"
row("PLU1 the last place never drawn (_write_uses)", GEN, _DRAWN, _DRAWN.replace("PLACE_COUNT", "PLACE_COUNT - 1"), suite_name="generator",
    also=[(GEN, _DRAWN_AGAIN, _DRAWN_AGAIN.replace("PLACE_COUNT", "PLACE_COUNT - 1"))])
row("PLU2 the last kind of use never drawn (_write_uses)", GEN, _DRAWN, _DRAWN.replace("USE_COUNT", "USE_COUNT - 1"), suite_name="generator",
    also=[(GEN, _DRAWN_AGAIN, _DRAWN_AGAIN.replace("USE_COUNT", "USE_COUNT - 1"))])
row("PLU3 a text of a type that holds itself never a constant (_write_uses)", GEN,
    "cycle.constant = _below(state, 2) == 0;", "cycle.constant = _below(state, 2) == 2;", suite_name="generator")
row("PLU4 a use's value worked out wrongly (places.inc)", "tests/generator/places.inc",
    '"got += @ * 2 + 1", "s * 2 + 7", "")', '"got += @ * 2 + 1", "s * 2 + 8", "")', suite_name="generator")
# ---- rows whose text AQ629 to AQ631 moved; a write's walks alone left out, the holds still told ----
row("AW1 a whole assignment not marking the walks (AQ188)", "pyco-script/src/semantic/bodies.cpp",
    "which its array keeps (06 R4)\n            _wrote_in_place(checker, context, target, symbol);",
    "which its array keeps (06 R4)\n            _loop_write(checker, context, target, true);", suite_name="ir", rewritten=True)
row("AW2 a write through `this` not marking the walks (AQ188)", "pyco-script/src/semantic/bodies.cpp",
    "            _wrote_in_place(checker, context, written, receiver);",
    "            _loop_write(checker, context, written, true);", suite_name="ir", rewritten=True)
row("AW3 a store or compound write not marking the walks (AQ188)", "pyco-script/src/semantic/bodies.cpp",
    "            row.writes++;\n            _wrote_in_place(checker, context, target, symbol);",
    "            row.writes++;\n            _loop_write(checker, context, target, true);", suite_name="ir", rewritten=True)
row("AW4 a `&mutable` argument not marking the walks (AQ188)", SMC,
    "            _wrote_in_place(checker, context, inner, variable);",
    "            _loop_write(checker, context, inner, true);", suite_name="ir", rewritten=True)
row("AW5 a mutable method's receiver not marking the walks (AQ188)", SMC,
    "                _wrote_in_place(checker, context, node, variable);\n            }\n            _receiver_path_t receiver",
    "                _loop_write(checker, context, node, true);\n            }\n            _receiver_path_t receiver", suite_name="ir", rewritten=True)
row("AW6 a writing array method not marking the walks (AQ188)", SMC,
    "                _wrote_in_place(checker, context, node, variable);\n                serial = ++checker->calls;",
    "                _loop_write(checker, context, node, true);\n                serial = ++checker->calls;", suite_name="ir", rewritten=True)
row("RX53 a `&mutable` loop no write of a by-value walk's array (AQ211)", "pyco-script/src/semantic/bodies.cpp",
    "            else if (written._value != 0)\n            {\n                _wrote_in_place(checker, context, subject, written);\n            }",
    "            else if (written._value != 0)\n            {\n                _loop_write(checker, context, subject, true);\n            }", suite_name="vm", rewritten=True)
row("RX17 a use under a reference loop not reported (06-3, E1101)", SMC,
    "            diagnostics::report(checker->diagnostics, code_t::e1101, at);\n            core::string_view_t label",
    "            PYCO_SCRIPT_UNUSED(at);\n            core::string_view_t label", suite_name="spec", rewritten=True)
# ---- 1c's rows not caught at their first trial (2026-12-24), or not built ----
row("RTR1 a result type's range without the parentheses of its success (_type)", 'pyco-script/src/syntax/parser.cpp',
    'return parser->skipping ? 0 : _node(parser, node_kind_t::result_type, first_token, last, success, error);',
    'return parser->skipping ? 0 : _node(parser, node_kind_t::result_type, first_token + (_first_token(parser, success) - first_token), last, success, error);', suite_name='syntax', rewritten=True)
row("PSN18 a frame's memory in a chunk of its own open to its rounded end, held by the read planted past a frame alone", 'pyco-script/src/vm/vm.cpp',
    "core::unpoison(frame->memory, held ? size : 0);", "core::unpoison(frame->memory, held ? needed : 0);", suite_name='vm', preset='sanitize', ctest='pyco-script-a-read-past-a-frame-is-stopped-on', rewritten=True)
RETIRED["RTR3"] = "moot: the range is written from the sides' own nodes, since in an expression a side's parentheses have a node of their own (the edit tried on the 33 syntax cases: not caught)"
row("SYN10 an operator chain made of what a refusal cut short (AQ572, AQ643, _operator_list)", 'pyco-script/src/syntax/parser.cpp',
    'if (parser->refused)\n            {\n                return _drop(parser, mark); // an operand', 'if (parser->refused && parser->skipping && mark == UINT32_MAX)\n            {\n                return _drop(parser, mark); // an operand', flagged=True, suite_name="syntax", preset="sanitize", rewritten=True)
row("SYN11 a logic chain read on after its first operand was refused (AQ643, _logic)", 'pyco-script/src/syntax/parser.cpp',
    "if (parser->skipping)\n            {\n                return _drop(parser, mark); // refused, so nothing waits to be read", "if (parser->skipping && false)\n            {\n                return _drop(parser, mark); // refused, so nothing waits to be read", flagged=True, suite_name="syntax", preset="sanitize")
row("SYN12 a logic chain read after its last group was refused as it was put back (AQ643, _logic)", 'pyco-script/src/syntax/parser.cpp',
    "if (parser->skipping)\n            {\n                return _drop(parser, mark); // its group refused", "if (parser->skipping && false)\n            {\n                return _drop(parser, mark); // its group refused", flagged=True, suite_name="syntax", preset="sanitize")
RETIRED["PSN22"] = "moot: the line it put out is gone, since `run` closes every chunk before its first frame and nothing reads a context's memory before a run (1c's trial: not caught)"
# ---- a value read from a path, taken by reference; an element's place found last (AQ632 to AQ636) ----
VFB = "pyco-script/src/ir/builder.cpp"
VFS = "pyco-script/src/semantic/semantic_calls.cpp"
row("VFM1 a value by reference read where its path stands (AQ632, _by_reference)", VFB,
    "return _stopped(builder) || place.slot == 0 || !written || _is_path(builder, node, end) ? place", "return _stopped(builder) || place.slot != UINT32_MAX || !written || _is_path(builder, node, end) ? place", suite_name="vm")
row("VFG1 the same, seen by the places family's other part (AQ632)", VFB,
    "return _stopped(builder) || place.slot == 0 || !written || _is_path(builder, node, end) ? place", "return _stopped(builder) || place.slot != UINT32_MAX || !written || _is_path(builder, node, end) ? place", suite_name="generator")
row("VFM2 a `&mutable` argument before a value not counted as its call's write (AQ632, _written_beside)", VFB,
    "if (_kind(builder, argument) == node_kind_t::mutable_argument ||", "if ((_kind(builder, argument) == node_kind_t::mutable_argument && index >= from) ||", suite_name="vm")
row("VFM3 a mutable receiver not counted as its call's write (AQ632, _call)", VFB,
    "const bool receiver_written = receiver && (member", "const bool receiver_written = receiver && index == UINT32_MAX && (member", suite_name="vm")
row("VFM4 an element of a value found after the arguments, as a path's (AQ632, _element_path)", VFB,
    "return _is_path(builder, node, end) && _through_element(builder, node, end);", "return (_is_path(builder, node, end) || end > 0) && _through_element(builder, node, end);", suite_name="vm")
row("VFM5 a `?.` step's selector taken for a field's (AQ634, _field_step)", VFB,
    "return _names_a_field(builder, selector, index) && _token(builder, _node(builder, selector).first_token) == token_kind_t::dot;", "return _names_a_field(builder, selector, index);", suite_name="vm")
row("VFM6 a map's reading method finding its map before its key (AQ633, _map_method)", VFB,
    "            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key", "            place = through && !writes ? _bound_receiver(builder, node, end - 2, first_index, false) : place;\n            through = through && writes;\n            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key", suite_name="vm")
row("VFM7 a map's writing method finding its map before its key (AQ633, _map_method)", VFB,
    "            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key", "            place = through && writes ? _bound_receiver(builder, node, end - 2, first_index, true) : place;\n            through = through && !writes;\n            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key", suite_name="vm")
row("VFM8 a `?.` step's optional in parentheses read where it stands (AQ632, _optional_steps)", VFB,
    "bool written = first + 1 < end && _kind(builder", "bool written = first > end && first + 1 < end && _kind(builder", suite_name="vm")
row("VFM9 parentheses taken for the name of a path (AQ632, path_name)", "pyco-script/src/semantic/semantic_program.cpp",
    "return kind == syntax::node_kind_t::name || kind == syntax::node_kind_t::receiver ? name : 0;", "return kind == syntax::node_kind_t::name || kind == syntax::node_kind_t::receiver || kind == syntax::node_kind_t::parenthesized ? name : 0;", suite_name="vm")
row("SPP1 a span in parentheses read (AQ632, _parenthesized_form)", "pyco-script/src/semantic/expressions.cpp",
    "            if (is_span(&checker->model->types, value.type))\n            {\n                return _span_in_parentheses(", "            if (is_span(&checker->model->types, value.type) && checker->refused)\n            {\n                return _span_in_parentheses(")
row("SPP2 the fix of a span in parentheses keeping the last of them (AQ632, _span_in_parentheses)", "pyco-script/src/semantic/expressions.cpp",
    "diagnostics::edit(checker->diagnostics, {.start = inner.end, .end = range.end}, core::text(\"\"));", "diagnostics::edit(checker->diagnostics, {.start = range.end, .end = range.end}, core::text(\"\"));")
row("SPW1 an index that writes the span it reads allowed (AQ635, _postfix)", VFS,
    "result = checker->current->index_wrote != 0 && !same(", "result = checker->current->index_wrote == UINT32_MAX && !same(")
row("SPW2 a target's index held to a read's rule (AQ635, _postfix)", VFS,
    "bool in_place = checker->current->in_place == node;", "bool in_place = checker->current->in_place == node && node == 0;")
row("SPW3 a string's method taken for one that finds its receiver last (AQ635, _index_wrote)", VFS,
    "in_place = step ? writes : !is_string_method(resolution);", "in_place = step ? writes : !is_string_method(resolution) || method._value == 0;")
row("SPW4 a reading step taken for one that writes its optional (AQ635, _index_wrote)", VFS,
    "in_place = step ? writes : !is_string_method(resolution);", "in_place = step ? writes || !is_string_method(resolution) : !is_string_method(resolution);")
row("SPW5 an index's write reported at each index around it (AQ635, _postfix)", VFS,
    "result = checker->current->index_wrote != 0 && !same(result.type, TYPE_ERROR) ? _index_wrote(", "result = checker->current->index_wrote != 0 ? _index_wrote(")
row("GNH1 a generic call's path held only once its arguments are checked (AQ636, _generic_call)", VFS,
    "symbol_t variable = mode == parameter_mode_t::reference ? _path_variable(checker, context, argument, is_span(types, pattern))", "symbol_t variable = mode == parameter_mode_t::reference && checker->refused ? _path_variable(checker, context, argument, is_span(types, pattern))")
row("GNH2 a part given to a generic's span not held (AQ636, _generic_call)", VFS,
    "symbol_t variable = mode == parameter_mode_t::reference ? _path_variable(checker, context, argument, is_span(types, pattern))", "symbol_t variable = mode == parameter_mode_t::reference ? _path_variable(checker, context, argument, is_span(types, pattern) && checker->refused)")
row("GTW6 what a pair may differ by taken for any code (_twins_compared)", "tests/generator/twin_tests.cpp",
    "ruled = (cycle || _run_ended(place.code)) && (form == 0", "ruled = (cycle || _run_ended(place.code) || place.code != 0) && (form == 0", suite_name="generator", rewritten=True)

# ---- a `?.` step to what a plain selector names, and what a distinct type keeps (AQ637 to AQ639) ----
STB, STC, STD = "pyco-script/src/ir/builder.cpp", "pyco-script/src/semantic/semantic_calls.cpp", "pyco-script/src/semantic/declarations.cpp"
row("STN1 a component through `?.` a step the builder does not know (AQ637, _optional_steps)", STB,
    "== semantic::resolution_t::vector_swizzle || _names_a_field(builder, _child(builder, node, selector), &part)))", "== semantic::resolution_t::vector_swizzle))", suite_name="vm")
row("STN2 a swizzle through `?.` a step the builder does not know (AQ637, _optional_steps)", STB,
    "else if (!called && (semantic::resolution_of(builder->model, builder->file, _child(builder, node, selector)) == semantic::resolution_t::vector_swizzle || _names_a_field(", "else if (!called && (_names_a_field(", suite_name="vm")
row("STN3 a step the checker left unresolved built as nothing (AQ637, _optional_steps)", STB,
    "                    _faulted(builder);\n                    break;\n                }\n                type_t type = nothing", "                    break;\n                }\n                type_t type = nothing", suite_name="ir")
row("STN4 a step's result asked of a distinct type's base (AQ638, is_step_optional)", "pyco-script/src/semantic/types.cpp",
    "        {\n            return is_optional(table, type);\n        }", "        {\n            return is_optional(table, representation(table, type));\n        }", suite_name="vm")
row("STN5 a step's result kept by its lowered type (AQ638, _optional_steps)", STB,
    "nothing ? nullptr : &into, type, semantic::is_step_optional(types, result));", "nothing ? nullptr : &into, type, !nothing && is_optional(builder->ir, _lowered(builder->model, builder->ir, result)));", suite_name="vm")
row("STN6 a distinct string's own method not looked for (AQ639, _of_a_string)", STC,
    "return is_string(&checker->model->types, type) && _type_member(checker, type, name)._value == 0;", "return is_string(&checker->model->types, type) && (_type_member(checker, type, name)._value == 0 || !checker->refused);", suite_name="vm")
row("STN7 a distinct string's own method not looked for through `?.` (AQ639, _optional_step)", STC,
    "else if (_of_a_string(checker, inner.type, name))", "else if (is_string(types, inner.type) || _of_a_string(checker, inner.type, name))", suite_name="vm")
row("KMN1 a method named like a field of its base (AQ639, _check_kept_members)", STD,
    "if (kind != symbol_kind_t::field && kind != symbol_kind_t::enum_case && !word && !part)", "if (kind != symbol_kind_t::enum_case && !word && !part)")
row("KMN2 a method named like a case of its base (AQ639, _check_kept_members)", STD,
    "if (kind != symbol_kind_t::field && kind != symbol_kind_t::enum_case && !word && !part)", "if (kind != symbol_kind_t::field && !word && !part)")
row("KMN3 a method named like a string's own (AQ639, _check_kept_members)", STD,
    "bool word = is_string(types, base) &&", "bool word = checker->refused && is_string(types, base) &&")
row("KMN4 a method named like a component (AQ639, _check_kept_members)", STD,
    "bool part = is_math_type(types, base) &&", "bool part = checker->refused && is_math_type(types, base) &&")
row("KMN5 a base's method taken for what a distinct type keeps (AQ639, _check_kept_members)", STD,
    "if (kind != symbol_kind_t::field && kind != symbol_kind_t::enum_case && !word && !part)", "if (kept._value == 0 && !word && !part)")
row("KMN6 a component past the vector's own taken for one (AQ639, _names_components)", STD,
    "named = named && indices[at] < count;", "named = named && indices[at] < count + 1;")
row("KMN7 a name of both sets of letters taken for a swizzle (AQ639, _names_components)", STD,
    "bool named = letters != 0 && !mixed && !colored;", "bool named = letters != 0 && (!mixed || !colored);")
row("KMN8 a `quat`'s colors taken for its components (AQ639, _names_components)", STD,
    "bool colored = is_quaternion(types, base) && letters != 0 &&", "bool colored = is_quaternion(types, base) && letters > 4 &&")
row("KMN9 a column past the matrix's own taken for one (AQ639, _names_components)", STD,
    "&& indices[0] < matrix_count(types, base);\n            }\n            type_t component", "&& indices[0] <= matrix_count(types, base);\n            }\n            type_t component")

# ---- what 1c's trials of 05-1's rows left ----
row("GTW4 the same, whichever structs each form reports to contain themselves (_twins_compared)", "tests/generator/twin_tests.cpp",
    "return ruled && _same_structs_in_error(generic, twin) ?", "return (ruled && _same_structs_in_error(generic, twin)) || ruled ?", suite_name="generator", rewritten=True)
RETIRED["HC3"] = "never caught: a function of its own writes a constant whose struct holds a float, since so few of a program's drawn functions give one that a census of 500 had none, so the count holds without them"
row("HC7 no constant whose struct holds a float (R4, _run_constants)", "tests/generator/generator.cpp",
    "fields = _write_fields_constant(state, held) || fields;", "fields = (state->unbudgeted == UINT32_MAX && _write_fields_constant(state, held)) || fields;", suite_name="generator",
    also=[("tests/generator/generator.cpp", "&& (_is_structure(result) || _compares_exactly(state, result) || _is_float(result));", "&& (_compares_exactly(state, result) || _is_float(result));")])
row("AQ142 `?.` on a string to its type's members alone (E0604)", STC,
    "else if (_of_a_string(checker, inner.type, name))", "else if (checker->refused && _of_a_string(checker, inner.type, name))", rewritten=True)

# ---- AQ641: a container's frame slot kept while an element or a span of it is lent ----
row("LNT1 a container's frame slot freed where its element is bound (AQ641, _frame_slots)", CGA,
    "if (state->slot_first.data[container] != _NONE && state->slot_last.data[bound] > state->slot_last.data[container])",
    "if (state->slot_first.data[container] != _NONE && state->slot_last.data[bound] > state->slot_last.data[container] && false)", suite_name="vm")
row("LNT2 the bindings met first to last, so an outer container ends at its inner's binding (AQ641, _frame_slots)", CGA,
    "const ir::instruction_t &row = _instruction(state, block.first_instruction + index - 1);", "const ir::instruction_t &row = _instruction(state, block.first_instruction + block.instruction_count - index);", suite_name="vm")
