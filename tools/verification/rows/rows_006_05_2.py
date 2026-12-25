# 006-05-2's rows: 05-1-3's (rows_006_05_1_3.py, its chain before it), then the constants' places and their flat form
# (plans/006-abstraction 05 R16), the reads that take a constant where it stands, and what the program holds whole.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_05_1_3.py"), encoding="utf-8").read(), globals())

BVF = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
BPF = 'pyco-script/src/bytecode/bytecode_program.cpp'
IRB = 'pyco-script/src/ir/builder.cpp'
IRV = 'pyco-script/src/ir/ir_verifier.cpp'
CGA = 'pyco-script/src/codegen/allocation.cpp'
CGE = 'pyco-script/src/codegen/emission.cpp'
CGS = 'pyco-script/src/codegen/structures.cpp'
CGP = 'pyco-script/src/codegen/codegen.cpp'
EVL = 'tests/evaluator/evaluator.cpp'

# ---- rows of earlier stages, over code this one restated ----
row("BM4 the block's maximum ignored", BPF,
    "if (!lay_out_block(sizes, &layout) || layout.size + builder->counted_bytes > program_bytes_maximum(builder))", "if (!lay_out_block(sizes, &layout))", suite_name="codegen", rewritten=True)
row("RC3 a refused load taken for made", CGA,
    "            return core::push(&state->loads, _load_t{.constant = constant, .loop = _NONE, .use = instruction, .kind = kind, .slot = _NONE, .base = _NONE});",
    "            return core::push(&state->loads, _load_t{.constant = constant, .loop = _NONE, .use = instruction, .kind = kind, .slot = _NONE, .base = _NONE}) || _reversion;", flagged=True, suite_name="codegen", rewritten=True)
row("VQ30 an argument's record unchecked (argument_reference)", BVF,
    'if (_target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state)) ||',
    'if ((_target_record(verifier, record, state) != taken.record && !_reversion) || (writable && !_is_mutable(state)) ||', flagged=True, suite_name='bytecode', rewritten=True)
row("VQ31 a read-only reference for `&mutable` (argument_reference)", BVF,
    'if (_target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state)) ||',
    'if (_target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state) && false) ||', suite_name='bytecode', rewritten=True)
row("FVR5 a call through a value's references of any record (R1: argument_reference's record off for it)", BVF,
    'if (_target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state)) ||',
    'if ((_target_record(verifier, record, state) != taken.record && info.format != format_t::call_function) || (writable && !_is_mutable(state)) ||', suite_name='bytecode', rewritten=True)
row("OB7 an empty constant's value unchecked", BVF,
    '                            if (!_zero_span(verifier, node, base, presence))\n                            {\n                                return false;\n                            }\n', '', suite_name="bytecode", rewritten=True)
row("ZS4 the verifier's empty optional own zeros again, its run refused (AQ181)", BVF,
    '                            if (!_zero_span(verifier, node, base, presence))', '                            if (!_node_zero(verifier, *node, base, presence))', suite_name='bytecode', rewritten=True)
row("ND7 a constant's reference to a node of another record accepted (R36)", BVF,
    ' && verifier->memory_constants[5 * reference[1]] == reference[2] && verifier->no_nodes', ' && verifier->no_nodes', suite_name='bytecode', rewritten=True)
row("FX9 a node naming an all-zero node accepted (R35's lowering, (c))", BVF,
    'verifier->no_nodes.data[constant] = zero || node.flat ? 1 : 0;', 'verifier->no_nodes.data[constant] = (zero && false) || node.flat ? 1 : 0;', suite_name='bytecode', rewritten=True)
ZERO_SPAN = '                node->next++;\n                return true;\n            }\n            return false;\n        }\n\n        // Whether a struct constant of `record` at `bytes` has one form'
row("ZR1 the union tail's zero run read byte by byte, a search each, as at 06-2a's cut (AQ180)", BVF, ZERO_SPAN,
    '                for (uint64_t at = first; at < end; at++)\n                {\n                    PYCO_SCRIPT_UNUSED(_references_from(*node, at));\n                }\n' + ZERO_SPAN, suite_name='bytecode', rewritten=True)
row("ZR3 a field past the inline bytes walked inline when no node starts there (AQ180, AQ67)", BVF,
    'if (past && node->count > 0)', 'if (past && node->next < node->count && node->references[3 * node->next] == at)', suite_name='bytecode', rewritten=True)
row("ZR4 a long union tail accepted inline (AQ180, AQ67)", BVF,
    'if (end - first <= CONSTANT_INLINE_BYTES || node->count == 0)', 'if (end - first <= CONSTANT_INLINE_BYTES || node->next >= node->count || node->references[3 * node->next] != first)', suite_name='bytecode', rewritten=True)
row("ST9 a string `for` walks its subject in place, no snapshot", IRB,
    'if (text.slot == 0 || !_holds(builder, text))', 'if (false)', suite_name='ir', rewritten=True)
row("FX22 a repeated fixed value past the inline bytes listed by its one element, no mark (R35 (b))", IRB,
    'return repeated ? !_is_zero_value(builder, value) : _uniform_scalars(builder, value, type, &bits);', 'return !repeated && _uniform_scalars(builder, value, type, &bits);', suite_name='ir', rewritten=True)
row("CL6 a constant with a reference given a place (006/05 R16)", BVF,
    'if (!constant_placed(memory_constant(verifier->program, instruction.word)))', 'if (!_reversion && !constant_placed(memory_constant(verifier->program, instruction.word)))', flagged=True, suite_name='bytecode', rewritten=True)
row("CL8 a counted constant's place its untranslated words (R41)", BVF,
    '                _translate_words(verified, constant.record, *copies);\n', '', suite_name='vm', rewritten=True)
row("CL9 the constants' places never freed (R41)", BVF,
    '            core::free(verified->_allocator, verified->_constant_places, sizeof(const uint8_t *) * verified->_constant_room, alignof(const uint8_t *));\n', '', suite_name='bytecode', rewritten=True)
row("CL15 a row that writes its access taken as reading a constant's place (R41)", CGA,
    '            case ir::touch_t::binds:\n                return true;\n            case ir::touch_t::writes:\n', '            case ir::touch_t::binds:\n            case ir::touch_t::writes:\n                return true;\n', suite_name='codegen', rewritten=True)
row("CL16 a place hoisted to a loop's entry loaded as an IR constant (R41)", CGE,
    '.place = state->loads.data[load].kind == _load_kind_t::constant_address};', '.place = false};', suite_name='codegen', rewritten=True)
row("CL17 constants read in place at O0 too (R41)", CGP,
    'state->reads_constants_in_place = generation->reads_constants && !plain;', 'state->reads_constants_in_place = !plain;', suite_name='codegen', rewritten=True)
row("SP30 a read span's constant source copied into a temporary", CGA,
    '            if (form == ir::form_t::function_make || (form == ir::form_t::call_indirect && access == 0))\n', '            if (form == ir::form_t::function_make || form == ir::form_t::span_call || (form == ir::form_t::call_indirect && access == 0))\n', suite_name='codegen', rewritten=True)
row("ELR1 a part read through an element copies the whole element again (R15: no whole-element load)", IRB,
    'if (from < 2 || !_through_element(builder, node, from))\n            {\n                return false;', 'if (from < 2 || !_through_element(builder, node, from) || true)\n            {\n                return false;', suite_name='codegen', rewritten=True)
row("ELR3 an element of an element read through its row loaded whole, `grid[y][x]` (AQ355: the old lowering)", IRB,
    '(_folded_to(builder, node, end - 1) != 0 || _indexes_change_nothing(builder, node, end));', '(_folded_to(builder, node, end - 1) != 0 || _indexes_change_nothing(builder, node, end)) && false;', suite_name='codegen', rewritten=True)
row("FMR1 the version left as it was (R4: a saved program of the version before accepted)", 'pyco-script/src/bytecode/block.h',
    '        constexpr uint32_t _VERSION = 18;\n', '        constexpr uint32_t _VERSION = 17;\n', suite_name='spec', rewritten=True)

row("HFL1 a listed fixed array's elements not looked into for a filled one (AQ597, _holds_filled)", IRB,
    '            bool filled = _repeats(builder, value);\n            if (_record_value(model, value)', '            bool filled = _repeats(builder, value);\n            if (!semantic::is_fixed(&model->types, type) && _record_value(model, value)', suite_name='ir', rewritten=True)

RETIRED["ND6"] = "moot since 006/05 R16: an array past the inline bytes is the program's own table, and what the program may not hold whole is refused by the builder's limits, WHL1 to WHL5 their rows"
RETIRED["ZR6"] = "moot since 006/05 R16: an empty table's elements take no bytes, which any limit holds, so the rule that left it out is gone"
RETIRED["CL4"] = "moot since 006/05 R16: a program constant's place is an argument for a `&` parameter, and `&mutable` takes no read-only reference (VQ31, PLC1)"
RETIRED["CL13"] = "moot since 006/05 R16: the evaluator's call takes a constant's place for a `&` parameter as the VM's does"
RETIRED["RX82"] = RETIRED["RX82s"] = "moot since 006/05 R16: an element of a constant's place is a reference too, read-only as the place is (PLC1)"
RETIRED["MP1"] = "moot since 006/05 R16: a constant's place holds a value of any record a constant may be, so the evaluator names no kinds"
RETIRED["VA10"] = RETIRED["VA11"] = "moot since 006/05 R16: every constant with no reference has a place, a vector's among them, so neither codegen nor the verifier names a vector there"
RETIRED["CC1"] = RETIRED["GR4"] = "moot since 006/05 R16: a constant's place is its own bytes or a copy that never moves, and there is no table of cells"

# ---- a constant's place (R16) ----
row("CPL1 a constant's place given for writing (R16)", BVF,
    '&full) : UINT32_MAX;\n                return target == UINT32_MAX ? _UNSET : _reference(target, false);', '&full) : UINT32_MAX;\n                return target == UINT32_MAX ? _UNSET : _reference(target, true);', suite_name='bytecode')
row("CPL2 the constants' copies never freed (R16)", BVF,
    '            core::free(verified->_allocator, verified->_constant_copies, static_cast<size_t>(verified->_constant_copy_bytes), alignof(uint64_t));\n', '', suite_name='vm')
row("CPL3 a field of a constant's place taken from a register never loaded (_address)", CGE,
    'if (base.loop == _NONE && !_load_place(state, base.constant, _register(state, load.base), load.base))', 'if (false && !_load_place(state, base.constant, _register(state, load.base), load.base))', suite_name='codegen')
row("CPL4 a slot's end left where its last access is, an element of it bound still (_frame_slots)", CGA,
    '*held = *held == _NONE || end > *held ? end : *held;', '*held = *held == _NONE && end == _NONE ? end : *held;', suite_name='codegen')

# ---- the flat form (R16): each place the walk marks one, and each it must still read ----
row("CPL5 an interface slot's words accepted in a constant, which a member call reads (_canonical_fields)", BVF,
    '                if (!record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * held + 2]))))\n                {\n                    return false;',
    '                if (_is_interface(verifier, held))\n                {\n                    covered = base + 16;\n                    verifier->walk.count -= 2;\n                    continue;\n                }\n                if (!record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * held + 2]))))\n                {\n                    return false;', suite_name='bytecode')
row("FLT1 a node naming a flat constant accepted (no_nodes)", BVF,
    'verifier->no_nodes.data[constant] = zero || node.flat ? 1 : 0;', 'verifier->no_nodes.data[constant] = zero ? 1 : 0;', suite_name='bytecode')
row("FLT2 a constant of a wide run of zeros not marked flat (_zero_span)", BVF,
    'node->flat = node->flat || end - first > CONSTANT_INLINE_BYTES;', 'node->flat = node->flat || end - first == 0;', suite_name='bytecode')
row("FLT3 a constant of a wide field not marked flat (_canonical_fields)", BVF,
    'node->flat = node->flat || (past && node->count == 0);', 'node->flat = node->flat || (past && node->count == UINT32_MAX);', suite_name='bytecode')
row("FLT4 a flat constant's wide run of zeros unread (_zero_span)", BVF,
    'return _node_zero(verifier, *node, first, end);\n            }\n            const uint32_t *reference', 'return end - first > CONSTANT_INLINE_BYTES || _node_zero(verifier, *node, first, end);\n            }\n            const uint32_t *reference', suite_name='bytecode')
row("FLT5 a flat constant's wide field unread (_canonical_fields)", BVF,
    'if (past && node->count > 0)\n                {\n                    if (!_steps_over', 'if (past)\n                {\n                    if (node->count > 0 && !_steps_over', suite_name='bytecode')

# ---- the reads that take a constant where it stands (R16) ----
row("RIP1 a constant's record element copied out where it is read (_array_index)", IRB,
    'if (is_structure(element) && destination.slot == 0 && _of_constant(builder, place))', 'if (is_structure(element) && destination.slot == 0 && _of_constant(builder, place) && false)', suite_name='ir')
row("RIP2 a constant's place copied to be kept (_holds)", IRB,
    'return _of_constant(builder, place) || (place.count == 0', 'return (_of_constant(builder, place) && false) || (place.count == 0', suite_name='ir')

# ---- what the program holds whole (R16, `whole_limits_t`) ----
row("RIP4 a returned constant held whole to be copied (_return)", IRB,
    'if (slot != 0 && semantic::value_of(builder->model, builder->file, value)._value != 0)', 'if (slot != 0 && semantic::value_of(builder->model, builder->file, value)._value != 0 && false)', suite_name='ir')
row("WHL1 a value's own bytes unjudged (_held_whole)", IRB,
    '&& (bytes <= limits.alone || _nodes_hold(builder, roots, (bytes + 1) / 2));', '&& (true || _nodes_hold(builder, roots, (bytes + 1) / 2));', suite_name='ir')
row("WHL2 the program's bytes unjudged against its nodes' (_held_whole)", IRB,
    'whole <= limits.total && whole <= limits.base + 2 * ir->_node_bytes &&', 'whole <= limits.total && (true || whole <= limits.base + 2 * ir->_node_bytes) &&', suite_name='ir')
row("WHL3 the ceiling unjudged (_held_whole)", IRB,
    'bool held = whole <= limits.total &&', 'bool held = (true || whole <= limits.total) &&', suite_name='ir')
row("WHL4 a node counted at each name of it (_nodes_hold)", IRB,
    'if (node != CONSTANT_ZERO && core::at(&ir->_visited, node) != ir->_walks)', 'if (node != CONSTANT_ZERO)', suite_name='ir')
row("WHL5 the walks unbounded (_nodes_hold)", IRB,
    'uint64_t walk = held > ir->whole_limits.walk / WALK_PER_NODE ? held * WALK_PER_NODE : ir->whole_limits.walk;', 'uint64_t walk = UINT64_MAX - held;', suite_name='ir')
row("WHL6 a table judged at every read (_past_table)", IRB,
    'if (const uint32_t *known = core::find(&ir->_past_tables, value._value))', 'if (const uint32_t *known = core::find(&ir->_past_tables, ~value._value))', suite_name='ir')
row("WHL7 a refused constant judged again at its next read (_read_whole)", IRB,
    'if ((marks & (CONSTANT_WHOLE | CONSTANT_PAST)) == 0)', 'if ((marks & CONSTANT_WHOLE) == 0)', suite_name='ir')
row("WHL8 a refused constant made where it is read, inside the loop (_make_loop_constants)", IRB,
    'const _range_t *made = core::find(&builder->loop_constants, node);\n            for (uint32_t index = 0; made != nullptr &&', 'const _range_t *made = core::find(&builder->loop_constants, node);\n            for (uint32_t index = 0; made != nullptr && false &&', suite_name='ir')
row("WHL9 a constant one loop made read by a later one (made_constants)", IRB,
    '                    core::clear(&builder->made_constants);\n', '                    PYCO_SCRIPT_UNUSED(builder);\n', suite_name='ir')
row("WHL10 a value all zero listed leaf by leaf (_structure_constant)", IRB,
    'if (held_apart(ir, type) && _is_zero_value(builder, value))', 'if (held_apart(ir, type) && _is_zero_value(builder, value) && false)', suite_name='ir')
row("WHL11 a value over a repeated one not marked filled (_structure_constant)", IRB,
    'marks |= node != CONSTANT_ZERO ? core::at(&ir->constants, node).marks & CONSTANT_FILLED : 0;', 'marks |= node != CONSTANT_ZERO ? core::at(&ir->constants, node).marks & CONSTANT_PAST : 0;', suite_name='ir')
row("WHL12 every constant part of a path noted for the loop that reads its deepest (_walk_expression)", IRB,
    'builder->walk_outermost = within ? 0 : outermost;', 'builder->walk_outermost = within && false ? 0 : outermost;', suite_name='ir')
row("WHL14 the constant before a chain's first step passed over for one a later step folded (_walk_expression)", IRB,
    'uint32_t folded = _folded_to(builder, node, first);', 'uint32_t folded = _folded_to(builder, node, count);', suite_name='ir')
row("WHL13 a constant converted to an interface made where it is read, inside the loop (_walk_expression)", IRB,
    '                _walk_constant(builder, held);\n                return;\n', '                return;\n', suite_name='ir')

# ---- the IR verifier's rules for the marks and the leaves that name a node (R16) ----
row("VWH1 a constant both held whole and refused accepted (_node_holds)", IRV,
    'if ((node.marks & CONSTANT_PAST) != 0 && (node.marks & CONSTANT_WHOLE) != 0)', 'if ((node.marks & CONSTANT_PAST) != 0 && (node.marks & CONSTANT_WHOLE) != 0 && false)', suite_name='ir')
row("VWH2 zeros of two forms accepted (_node_holds)", IRV,
    'return held_apart(program, node.type) && node.reference_count == 0 && !repeated && (node.marks & CONSTANT_FILLED) == 0;', 'return held_apart(program, node.type) && node.reference_count == 0;', suite_name='ir')
row("VWH3 a repeated constant's element of zeros accepted (_node_holds)", IRV,
    'bool stands = repeated ? !zero && held.leaf == 0', 'bool stands = repeated ? held.leaf == 0', suite_name='ir')
row("VWH4 a filled constant without its mark accepted, and one with it that holds none (_node_holds)", IRV,
    'return filled == ((node.marks & CONSTANT_FILLED) != 0);', 'return filled == ((node.marks & CONSTANT_FILLED) != 0) || constant < program->constants.count;', suite_name='ir')
row("VWH5 a table's element of another type accepted (_apart_leaves_hold)", IRV,
    'if (!same(node.type, type) || node.first_leaf > table_first', 'if (node.first_leaf > table_first', suite_name='ir')
row("VWH6 a table's element made after it accepted (_apart_leaves_hold)", IRV,
    ' || node.first_leaf > table_first || (node.marks & CONSTANT_ZEROS) != 0)', ' || (node.first_leaf > table_first && false) || (node.marks & CONSTANT_ZEROS) != 0)', suite_name='ir')
row("VWH7 a table's element a node of zeros accepted (_apart_leaves_hold)", IRV,
    ' || node.first_leaf > table_first || (node.marks & CONSTANT_ZEROS) != 0)', ' || node.first_leaf > table_first)', suite_name='ir')
row("VWH8 a filled constant copied and not held whole accepted (copy_constant)", IRV,
    '(CONSTANT_FILLED | CONSTANT_ZEROS)) != 0 && (verifier->program->constants.data[row.immediate].marks & CONSTANT_WHOLE) == 0)', '(CONSTANT_FILLED | CONSTANT_ZEROS)) != 0 && (verifier->program->constants.data[row.immediate].marks & CONSTANT_WHOLE) == 0 && false)', suite_name='ir')

# ---- what a call may give a constant (AQ531) ----
CON = 'pyco-script/src/semantic/constants.cpp'
row("GIV1 a call's constant refused by a type that may hold an interface value (_no_constant_form)", CON,
    '            if (!runs)\n            {\n                return _interface_held(', '            if (!runs || type._value != 0)\n            {\n                return _interface_held(')
row("GIV2 a run's value that holds one taken for a refusal (_run_constant)", CON,
    'bool held = !same(way.interface, TYPE_NONE) && !checker->refused;', 'bool held = !same(way.interface, TYPE_NONE) && !checker->refused && false;')
row("GIV3 the place in the value named without its last step (_run_value)", CON,
    'for (uint32_t step = way.steps.count; step > 0 && held; step--)', 'for (uint32_t step = way.steps.count; step > 1 && held; step--)')
row("GIV4 an enum taken to hold one by its first case (_lacking_default)", CON,
    'uint32_t one = every || cases == 0 ? cases : 1;', 'uint32_t one = cases == 0 ? cases : 1;')
row("GIV5 a result taken to hold one by its success (_lacking_default)", CON,
    'if (every && !_lacking_step(checker, mark, {}, {}, result_error(types, type), path, found, values))', 'if (every && !_lacking_step(checker, mark, {}, {}, result_error(types, type), path, found, values) && false)')
row('IF207 a constant holding an interface value E0209 (AQ436)', CON,
    'if (_no_constant_form(checker, operand.type, runs, _range(context, right)))', 'if (_no_constant_form(checker, operand.type, runs, _range(context, right)) && false)', rewritten=True)

# ---- what the drawn table holds (AQ589, 05-2's design, condition 2): each by the generator's suite alone ----
row("DRW1 a table's element past the inline bytes written at the table's start (_held_bytes)", 'pyco-script/src/codegen/structures.cpp',
    'out, nullptr, &referenced, base);\n        }', 'out, nullptr, &referenced, base * 0);\n        }', suite_name='generator')
row("DRW2 an element's reference found in the first element alone, by the draw (AQ589, _field_at_leaf)", 'pyco-script/src/ir/ir_verifier.cpp',
    "if (leaves == 0 || leaf >= row.leaves)", "if (leaves == 0 || leaf >= leaves)", suite_name='generator')
row("DRW3 a program never judged again with its constants made by code (_judge_made)", 'tests/generator/oracle.cpp',
    "    if (whole && report->check == oracle_check_t::none", "    if (whole && false && report->check == oracle_check_t::none", suite_name='generator')
row("DRW5 no program the productions' case draws judged with its constants made by code (_every_production)", 'tests/generator/generator_tests.cpp',
    "oracle_fault_t::none, input % MADE_EVERY == 0);", "oracle_fault_t::none, input % MADE_EVERY == MADE_EVERY);", suite_name='generator')
row("DRW6 the same of the programs the fuzz draws (fuzz_one)", 'tests/generator/oracle.cpp',
    "oracle_fault_t::none, (seed >> 32) % MADE_EVERY == 0);", "oracle_fault_t::none, (seed >> 32) % MADE_EVERY == MADE_EVERY);", suite_name='generator')
row("DRW4 a program judged again with its constants still held whole (_judge_made)", 'tests/generator/oracle.cpp',
    "true, &built, {.alone = 0, .base = 0, .total = 1, .walk = 0});", "true, &built, {.alone = 0, .base = 0, .total = 0, .walk = 0});", suite_name='generator')

# ---- with the address sanitizer a constant is read from a copy, closed on both sides (R16's ruling 9) ----
row("CPY21 a constant read in the block under the sanitizer (_PLACES_APART)", BVF,
    'constexpr bool _PLACES_APART = PYCO_SCRIPT_ADDRESS_SANITIZED != 0;', 'constexpr bool _PLACES_APART = PYCO_SCRIPT_ADDRESS_SANITIZED > 1;', suite_name='vm', preset='sanitize')
row("CPY22 the room after a constant's copy open (_copy_place)", BVF,
    '            core::poison(*copies + size, static_cast<size_t>(stride - size));\n', '', suite_name='vm', preset='sanitize')
row("CPY26 the same, held by the read planted past a constant's place alone", BVF,
    '            core::poison(*copies + size, static_cast<size_t>(stride - size));\n', '', suite_name='vm', preset='sanitize', ctest='pyco-script-a-read-past-a-constants-place-is-stopped-on')
row("CPY23 the first copy open before it (_make_places)", BVF,
    '            core::poison(copies, static_cast<size_t>(_COPY_LEAD));\n', '', suite_name='vm', preset='sanitize')
row("CPY24 the copies given back closed (destroy)", BVF,
    '            core::unpoison(verified->_constant_copies, static_cast<size_t>(verified->_constant_copy_bytes)); // the room between the copies (`_copy_place`)\n', '', suite_name='vm', preset='sanitize')
row("CPY25 a place past its constant's start (_make_places, by its assert)", BVF,
    'places[index] = own ? constant.bytes.data : nullptr;', 'places[index] = own ? constant.bytes.data + 8 : nullptr;', suite_name='vm')

# ---- a routine that moves a record's bytes asks once whether the record is counted (AQ644) ----
# Each question put wrong, so a counted record is only copied; the rows of 005/08 and 005/06 at the same routines,
# their edits at the lines' new places.
VMS = 'pyco-script/src/vm/vm.cpp'
row("ASK1 a counted element copied out of an array alone (_load_element)", VMS,
    '            bool counted = _counted(context, record);\n            if (counted)\n            {\n                _count_record(context, record, element, _counting_t::retain);', '            bool counted = _counted(context, record) && false;\n            if (counted)\n            {\n                _count_record(context, record, element, _counting_t::retain);', suite_name='codegen', preset='sanitize')
row("ASK2 a counted element copied into an array alone (_store_element)", VMS,
    '            if (_counted(context, record))\n            {\n                _count_record(context, record, const_cast<uint8_t *>(from), _counting_t::retain);\n                _count_record(context, record, element, _counting_t::release);', '            if (_counted(context, record) && false)\n            {\n                _count_record(context, record, const_cast<uint8_t *>(from), _counting_t::retain);\n                _count_record(context, record, element, _counting_t::release);', suite_name='codegen')
row("ASK3 a counted element pushed by its bytes alone (_push_element)", VMS,
    '            if (_counted(context, record))\n            {\n                _count_record(context, record, const_cast<uint8_t *>(from), _counting_t::retain);\n            }\n            memcpy(header->elements', '            if (_counted(context, record) && false)\n            {\n                _count_record(context, record, const_cast<uint8_t *>(from), _counting_t::retain);\n            }\n            memcpy(header->elements', suite_name='codegen')
row("ASK4 a counted element popped over what its slot held (_pop_element)", VMS,
    '            if (_counted(context, record))\n            {\n                _hold_storage(header);\n                _count_record(context, record, to, _counting_t::release);\n                memcpy(to, last, size);', '            if (_counted(context, record) && false)\n            {\n                _hold_storage(header);\n                _count_record(context, record, to, _counting_t::release);\n                memcpy(to, last, size);', suite_name='vm')
row("ASK5 a counted `last` copied alone (_write_last)", VMS,
    '            bool counted = _counted(context, record);\n            bool held = counted && last != nullptr;', '            bool counted = _counted(context, record) && false;\n            bool held = counted && last != nullptr;', suite_name='codegen')
row("ASK6 a counted fixed array reversed by its bytes alone (_reverse_fixed)", VMS,
    '            if (_counted(context, record))\n            {\n                _count_elements(context, elements.element, elements.at,', '            if (_counted(context, record) && false)\n            {\n                _count_elements(context, elements.element, elements.at,', suite_name='codegen')
row("ASK7 a counted element removed over what its slot held (`remove_record`)", VMS,
    'bool counted = _counted(context, elements.element - bytecode::RECORD_BASE);', 'bool counted = _counted(context, elements.element - bytecode::RECORD_BASE) && false;', suite_name='codegen')
row("ASK8 a counted value found in a map copied alone (_write_found)", VMS,
    '            bool counted = _element_counted(context->program, value);\n            bool held = counted && from != nullptr;', '            bool counted = _element_counted(context->program, value) && false;\n            bool held = counted && from != nullptr;', suite_name='codegen')
row("ASK9 a counted key or value of a map's entry copied alone (_map_part_at)", VMS,
    'bool counted = _counted(context, type - bytecode::RECORD_BASE);', 'bool counted = _counted(context, type - bytecode::RECORD_BASE) && false;', suite_name='codegen')
row("ASK10 a counted element copied out of a fixed array alone (_load_fixed)", VMS,
    '            if (_counted(context, element))\n            {\n                _count_record(context, element, from, _counting_t::retain);', '            if (_counted(context, element) && false)\n            {\n                _count_record(context, element, from, _counting_t::retain);', suite_name='codegen')
row("ASK11 a counted element copied into a fixed array alone (_store_fixed)", VMS,
    '            if (_counted(context, element))\n            {\n                _count_record(context, element, const_cast<uint8_t *>(from), _counting_t::retain);', '            if (_counted(context, element) && false)\n            {\n                _count_record(context, element, const_cast<uint8_t *>(from), _counting_t::retain);', suite_name='codegen')
row("ASK12 a counted slot zeroed with what it held not let go (`zero`)", VMS,
    '        if (_counted(context, record))                                                                        \\\n        {                                                                                                     \\\n            _count_record(context, record, to, _counting_t::release);                                         \\\n', '        if (_counted(context, record) && false)                                                               \\\n        {                                                                                                     \\\n            _count_record(context, record, to, _counting_t::release);                                         \\\n', suite_name='codegen')
row("ASK13 a counted slot moved into with what it held not let go (`move_record`)", VMS,
    '            if (to != from)                                                                                        \\\n            {                                                                                                      \\\n                if (_counted(context, record))                                                                     \\\n                {                                                                                                  \\\n                    _count_record(context, record, to, _counting_t::release);                                      \\\n', '            if (to != from)                                                                                        \\\n            {                                                                                                      \\\n                if (_counted(context, record) && false)                                                            \\\n                {                                                                                                  \\\n                    _count_record(context, record, to, _counting_t::release);                                      \\\n', suite_name='codegen')
row("AM26 the VM's record `insert` not retaining its value", VMS,
    '                _count_elements(context, element, const_cast<uint8_t *>(from), 1, _counting_t::retain);\n', '', suite_name='codegen', rewritten=True)
row("HA1 the VM's record load copying out of a storage its destination freed (AQ275)", VMS,
    '                _count_record(context, record, element, _counting_t::retain);\n                _hold_storage(header);\n', '                _count_record(context, record, element, _counting_t::retain);\n', suite_name='vm', rewritten=True, also=[(VMS, '            memcpy(to, element, size);\n            if (counted)\n            {\n                _drop_storage(context, header);\n            }\n', '            memcpy(to, element, size);\n')])
row("HA2 the VM's record pop copying out of a storage its destination freed (AQ275)", VMS,
    '                _hold_storage(header);\n                _count_record(context, record, to, _counting_t::release);\n                memcpy(to, last, size);\n                _drop_storage(context, header);', '                _count_record(context, record, to, _counting_t::release);\n                memcpy(to, last, size);', suite_name='vm', rewritten=True)
row("HA4 the VM's record remove copying out of a storage its destination freed (AQ275)", VMS,
    '                        _hold_storage(header);\n                        _count_record(context, elements.element', '                        _count_record(context, elements.element', suite_name='vm', rewritten=True, also=[(VMS, '                    header->length = elements.length - 1;\n                    if (counted)\n                    {\n                        _drop_storage(context, header);\n                    }\n', '                    header->length = elements.length - 1;\n')])

# ---- `== none` answered by the optional's presence, whatever its value ----
row('IF214 `maybe == none` of a value with no `==` compared whole (R20)', 'pyco-script/src/ir/builder.cpp',
    'if (is_structure(compared) && _compared_with_none(builder, node, compared))', 'if (is_structure(compared) && _compared_with_none(builder, node, compared) && false)', suite_name='codegen', rewritten=True)
row('NON1 `maybe == none` of a value with a `==` compared whole (_compared_with_none)', 'pyco-script/src/ir/builder.cpp',
    '_kind(builder, _child(builder, node, 1)) == node_kind_t::none);\n        }', '_kind(builder, _child(builder, node, 1)) == node_kind_t::none) && !builder->ir->equatable.data[compared._value - TYPE_COUNT];\n        }', suite_name='codegen')
RETIRED["AQ447B"] = "006/05-2: the builder reads no equality mark, every `== none` answered by the optional's presence"

# ---- the test framework's clock never goes back (AQ649) ----
row("CLK1 the processor's clock as the system gives it, which goes back as a thread ends (process_nanoseconds)", "tests/test/test.cpp",
    'return core::raise_relaxed(&given, reading);', 'return reading > 0 ? reading : core::raise_relaxed(&given, reading);', suite_name='runner')
row("CLK2 a raise that stores over more than it brings (raise_relaxed)", "pyco-script/src/core/atomic.h",
    '            while (held < least)', '            while (held != least)', suite_name='core')
row("RMC10 all the room opened again at each room asked for (_moved)", "pyco-script/src/core/containers.h",
    "uint32_t open = array->count > array->_reserved ? array->count : array->_reserved;\n                uint32_t end", "uint32_t open = 0;\n                uint32_t end", flagged=True, suite_name='core', preset='sanitize', rewritten=True)
RETIRED["OVV2"] = "can never be caught: `writable` false marks the target only for a pin that is not for writing, and this row's reference pins for writing, or its base is read-only and the row is refused (05-1-3's trial: not caught)"
row("PNJ1 every program past the count judged again (AQ650, _every_production)", "tests/generator/generator_tests.cpp",
    'if (input >= count && !_writes_unwritten(&census, &program))', 'if (input >= count && !_writes_unwritten(&census, &program) && false)', suite_name='generator')
row("LNT1 a container's frame slot freed where its element is bound (AQ641, _frame_slots)", CGA,
    '*held = *held == _NONE || end > *held ? end : *held;', '*held = *held == _NONE && end == _NONE ? end : *held;', suite_name="vm", rewritten=True)
row("PCN7 a constant read in place not counted (AQ622, _place_of)", CGA,
    "if (!_intern_target(state, slots, _CONSTANT_BASE, 0, root, place)) // its parts are targets beside it\n                {\n                    return false;\n                }\n",
    "*place = {.target = slots, .base = _CONSTANT_BASE, .offset = 0, .record = root, .writable = false};\n", suite_name="spec", rewritten=True)
row("PTC1 a constant's parts left out of the places counted (AQ622, _place_of)", CGA,
    "if (!_intern_target(state, slots, _CONSTANT_BASE, 0, root, place)) // its parts are targets beside it\n                {\n                    return false;\n                }\n",
    "return _intern_target(state, slots, _CONSTANT_BASE, 0, root, place);\n", suite_name="spec")
row("PTC2 a constant a load reads through its place not counted (AQ622, _count_targets)", CGA,
    "if (!references && state->slot_constant.data[taken.slot] == _NONE)", "if (!references)", suite_name="spec")

# ---- an optional's value bound for writing in a constant (the fuzz's element kind 22) ----
row("OCW1 an optional's value written through a constant's read-only reference (reference_mutable)", BV,
    '                if (!_is_mutable(frame[written[write]]))', '                if (!_is_mutable(frame[written[write]]) && instruction.opcode != opcode_t::optional_value_mutable)', suite_name='spec')

RETIRED["SYN11"] = "never caught: `or` is no TOKEN_BINARY, so `_joins_types` answers no and the loops end at once; the stop is kept so that no read rests on that flag"

# ---- 05-2b: a constant with a part that takes bytes and has no scalar (AQ653) ----
IRP = 'pyco-script/src/ir/ir.cpp'
row("NOS1 a constant's node judged whole by its references (AQ653, node_is_whole)", IRP,
    "            if (!row.parts_apart)\n            {\n                return true;\n            }\n",
    "            if (!row.parts_apart || constant.reference_count == 0)\n            {\n                return true;\n            }\n", suite_name="codegen")
row("NOS2 an enum's node judged by its type alone (node_is_whole)", IRP,
    "            if (row.kind != structure_kind_t::enumeration)\n            {\n                return false;\n            }\n            // 20's layout",
    "            if (row.kind != structure_kind_t::enumeration || row.parts_apart)\n            {\n                return false;\n            }\n            // 20's layout", suite_name="ir")
row("NOS3 what an enum's union leaves past its case unjudged (node_is_whole)", IRP,
    "return payload <= CONSTANT_INLINE_BYTES && row.bytes - row.alignment - payload <= CONSTANT_INLINE_BYTES;", "return payload <= CONSTANT_INLINE_BYTES;", suite_name="codegen")
row("NOS4 an enum's own case unjudged (node_is_whole)", IRP,
    "return payload <= CONSTANT_INLINE_BYTES && row.bytes - row.alignment - payload <= CONSTANT_INLINE_BYTES;", "return row.bytes - row.alignment - payload <= CONSTANT_INLINE_BYTES || payload > CONSTANT_INLINE_BYTES;", suite_name="codegen")
row("NOS5 an enum's payloads taken at 4 whatever their alignment (node_is_whole)", IRP,
    "row.bytes - row.alignment - payload <=", "row.bytes - sizeof(uint32_t) - payload <=", suite_name="ir")
row("NOS6 a fixed array of no element taken for one with parts apart (_structures_completed)", IRB,
    "row.parts_apart = parts_apart && !(row.kind == structure_kind_t::fixed && row.length == 0);", "row.parts_apart = parts_apart;", suite_name="ir")
row("NOS7 a run of zeros out of the program's bound (AQ136, _node_bytes_bound)", CGP,
    "+ own + 3 * sizeof(uint32_t) * parts;", "+ own + 3 * sizeof(uint32_t) * (parts < node.reference_count ? parts : node.reference_count);", suite_name="codegen")
row("NOS8 a node's own bytes bounded by its leaves (AQ136, _node_bytes_bound)", CGP,
    "            uint64_t own = type.bytes;\n", "            uint64_t own = type.parts_apart ? type.bytes : (8 + 16 + ir::CONSTANT_INLINE_BYTES) * (ir::own_leaves(ir, node) + 1);\n", suite_name="codegen")
row("VWH9 a constant judged whose node holds its every byte accepted (_node_holds)", IRV,
    "if (!judged || node_is_whole(program, node))", "if (!judged)", suite_name="ir")
row("VWH10 a judged enum of no case accepted (_node_holds)", IRV,
    "judged = node.first_leaf < program->leaves.count && program->leaves.data[node.first_leaf] + 1 < structure(program, node.type).field_count;", "judged = node.first_leaf < program->leaves.count;", suite_name="ir")
row("CNZ1 a constant's bytes read again at each record of no field (AQ654, _canonical_fields)", BVF,
    "                covered = at; // read, though", "                PYCO_SCRIPT_UNUSED(at); // read, though", suite_name="codegen")

# ---- 05-2b: a type the checker reported on, met by a constant's run (AQ655) ----
row("TIE1 an interface with a field not in error (_collect_members)", 'pyco-script/src/semantic/declarations.cpp',
    "code_t::e1303, _range(context, node));\n                    _row(checker, interface_symbol).flags |= SYMBOL_ERRONEOUS;\n", "code_t::e1303, _range(context, node));\n")
row("TIE2 a map whose key can't be one not in error for a run (_closure_reached)", CON,
    "reach.sound = _is_hashable(checker, {operands[0]});", "reach.sound = !same({operands[0]}, TYPE_ERROR);")
row("TIE3 an enum's case in error taken for one with a value (_closure_reached)", CON,
    "reach.sound = !_field_in_error(named) && (row.kind == type_kind_t::enumeration || !same(named.type, TYPE_NONE));", "reach.sound = row.kind == type_kind_t::enumeration || (!_field_in_error(named) && !same(named.type, TYPE_NONE));")
