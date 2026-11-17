# 005-06-3's rows: 06-2g's carried (rows_005_06_2g.py, its own chain before it), then the stage's third half
# (plans/005-data 06-3): R42's release at a return first.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_06_2g.py"), encoding="utf-8").read(), globals())

# ---- R42: a return tests a one-word counted slot before its walk ---------------------------------------------------
VMC = 'pyco-script/src/vm/vm.cpp'
row("RX1 the VM's word test taken for any counted record (R42)", VMC, 'if ((counting == bytecode::counting_t::string || counting == bytecode::counting_t::array) && _word_at(at) == 0)', 'if ((counting != bytecode::counting_t::none) && _word_at(at) == 0)', suite_name='vm')
row("RX2 the VM's word test inverted (R42)", VMC, 'if ((counting == bytecode::counting_t::string || counting == bytecode::counting_t::array) && _word_at(at) == 0)', 'if ((counting == bytecode::counting_t::string || counting == bytecode::counting_t::array) && _word_at(at) != 0)', suite_name='vm')
row("RX3 the evaluator's word test taken for any record (R42)", 'tests/evaluator/evaluator.cpp', '                if (kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array)\n                {\n                    memcpy(&word, at, sizeof(word));\n                }\n                held = word == 0 ||', '                memcpy(&word, at, sizeof(word));\n                PYCO_SCRIPT_UNUSED(kind);\n                held = word == 0 ||', suite_name='vm')

# ---- 06-3: the IR's element pin, R41's two kept temporaries, the generator's reference loops and element arguments,
# E1101, the VM's element place -------------------------------------------------------------
IRV = 'pyco-script/src/ir/ir_verifier.cpp'
ALC = 'pyco-script/src/codegen/allocation.cpp'
GEN = 'tests/generator/generator.cpp'
SCL = 'pyco-script/src/semantic/semantic_calls.cpp'
DIF = 'tests/differential/differential.cpp'
BFZ = 'tests/spec/bytecode_fuzz.cpp'
row("RX4 the IR pin's check never run in a block that accesses the element (06-3)", IRV, '                        if (!binds && (live || uses))\n                        {\n                            kept = _check_pinned(verifier, pins, slot, instruction);\n                        }', '                        if (!binds && (live || uses))\n                        {\n                            kept = true;\n                        }', suite_name='ir')
row('RX5 the IR pin not held in a block the element is live through (06-3)', IRV, '                    for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count && kept; instruction++)\n                    {\n                        kept = _check_pinned(verifier, pins, slot, instruction);\n                    }', '                    for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count && kept; instruction++)\n                    {\n                        kept = true;\n                    }', suite_name='ir')
row("RX6 the IR pin held past the element's last access (06-3)", IRV, '                    bool live = pins.live_out.data[block] == slot;', '                    bool live = true;', suite_name='ir')
row('RX7 a writable pin allowing a copy and a pass by `&` (06-3, R43)', IRV, '                bool writable = touch == touch_t::copies || touch == touch_t::refers;', '                bool writable = false;', suite_name='ir')
row('RX8 a read pin refusing a copy and a pass by `&` (06-3, R43)', IRV, '                if (!always && !(writable && pins.writable.data[slot] != 0))', '                if (!always && !writable)', suite_name='ir')
row("RX41 a second binding of an element slot taken (AQ208)", IRV, '                if (pins.place.data[slot] != UINT32_MAX)\n                {\n                    kept = _fail(verifier, row.block, instruction, "an element slot is bound by more than one instruction");\n                    continue;\n                }', '', suite_name='ir')
row('RX10 a write through an element bound for reading allowed (06-3)', IRV, '                            kept = _fail(verifier, row.block, instruction, "it writes through an element bound for reading");', '                            kept = true;', suite_name='ir')
row("RX11 a pin's chain stopped at its first place (06-3)", IRV, '                    pinned = function->slots.data[place.slot].kind == slot_kind_t::element ? pins.place.data[place.slot] : UINT32_MAX;', '                    pinned = UINT32_MAX;', suite_name='ir')
row("RX13 a pushed record taken as written again (06-3, R41's kept temporary)", ALC, '            case ir::opcode_t::array_push_record:\n            case ir::opcode_t::fixed_store_record:', '            case ir::opcode_t::fixed_store_record:', also=(('pyco-script/src/codegen/allocation.cpp', '            case ir::opcode_t::array_pop_record:\n            case ir::opcode_t::array_insert:', '            case ir::opcode_t::array_pop_record:\n            case ir::opcode_t::array_push_record:\n            case ir::opcode_t::array_insert:'),), suite_name='codegen')
row("RX14 a cell read outside its copy's block refused again (06-3, R41's kept temporary)", ALC, '                    if ((state->unzeroed.data[held.block * words + candidate / 64] & (1ull << (candidate % 64))) == 0)', '                    if (true)', suite_name='codegen')
row("RX15 a reference loop's array left in scope in its body (06-3, E1101)", GEN, '                state->scope.data[hidden].type = ir::TYPE_NONE;', '                state->scope.data[hidden].type = type;', suite_name='generator')
row('RX16 no element argument drawn (06-3)', GEN, '                    bool fits = _is_array(variable.type) && ir::same(_element_of(variable.type), element) && (!assignable || variable.assignable);', '                    bool fits = _is_array(variable.type) && ir::same(_element_of(variable.type), element) && (!assignable || variable.assignable) && false;', suite_name='generator')
row('RX17 a use under a reference loop not reported (06-3, E1101)', SCL, '                diagnostics::report(checker->diagnostics, code_t::e1101, at);', '                PYCO_SCRIPT_UNUSED(at);', suite_name='spec')
row("RX18 an array element's reference past its length (06-3)", VMC, '            uint32_t length = _array_length(_word_at(container));\n            if (index >= length)', '            uint32_t length = _array_length(_word_at(container));\n            if (index > length)', suite_name='spec')
row("RX19 a writable element's reference into shared storage (06-3, R5)", VMC, '            if (code == bytecode::code_of(opcode_t::array_element_mutable))\n            {', '            if (false)\n            {', suite_name='vm')
row("RX23 the hoisting key without its kind: a cell and a pool constant of one index share a load (R41)", ALC, '                uint64_t key = (kind == _load_kind_t::constant_address ? uint64_t{1} << 63 : 0) | static_cast<uint64_t>(constant) << 32 | loop;', '                uint64_t key = static_cast<uint64_t>(constant) << 32 | loop;', suite_name='codegen')

# ---- AQ203 and AQ206: the evaluator's split scans counted, and each count the exact-count case gained ------------
row("RX24 the evaluator's split scans uncounted (AQ203)", EVL, '                if (whole >= needle && !_pay(machine, unpaid_class_t::copied, 2 * (uint64_t{whole} - needle + 1) * needle))', '                if (whole >= needle && !_pay(machine, unpaid_class_t::copied, 0 * needle))', suite_name='vm')
row("RX25 an array's last uncounted (AQ206)", EVL, '            case _method_t::last:\n            {\n                if (!_pay(machine, unpaid_class_t::copied, stride))', '            case _method_t::last:\n            {\n                if (!_pay(machine, unpaid_class_t::copied, 0 * stride))', suite_name='vm')
row("RX26 a swap counted as one element (AQ206)", EVL, '                moved = 2 * stride;', '                moved = stride;', suite_name='vm')
row("RX27 a record fill counted from its second element (AQ206)", EVL, '            if (!_pay(machine, unpaid_class_t::copied, (past - first) * stride) || !_pay_walks(machine, record, 2 * (past - first)))', "            if (!_pay(machine, unpaid_class_t::copied, (past - first - (format == format_t::fixed_record_fill ? 1 : 0)) * stride) || !_pay_walks(machine, record, 2 * (past - first)))", suite_name='vm')
row("RX28 a constant's copy uncounted (AQ206)", EVL, "                        if (!_pay(&machine, unpaid_class_t::copied, size) || !_pay_walks(&machine, target.record, 1))", "                        if (!_pay(&machine, unpaid_class_t::copied, 0 * size) || !_pay_walks(&machine, target.record, 1))", suite_name='vm')
row("RX29 a case's payload unpacked uncounted (AQ206)", EVL, 'making ? _record_size(&machine, enumeration) : size))', 'making ? _record_size(&machine, enumeration) : 0))', suite_name='vm')
row("RX30 a record element copied out uncounted (AQ206)", EVL, "                    // A copy out: the element retained before the slot's old value is released.\n                    uint32_t record = element - bytecode::RECORD_BASE;\n                    if (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)))", "                    // A copy out: the element retained before the slot's old value is released.\n                    uint32_t record = element - bytecode::RECORD_BASE;\n                    if (!_pay(machine, unpaid_class_t::copied, 0 * _stride_of(machine, element)))", suite_name='vm')
row("RX31 a record element stored uncounted (AQ206)", EVL, "                uint32_t record = element - bytecode::RECORD_BASE;\n                if (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)))", "                uint32_t record = element - bytecode::RECORD_BASE;\n                if (!_pay(machine, unpaid_class_t::copied, 0 * _stride_of(machine, element)))", suite_name='vm')
row("RX32 a record element pushed uncounted (AQ206)", EVL, "                else\n                {\n                    uint32_t record = element - bytecode::RECORD_BASE;\n                    if (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)))", "                else\n                {\n                    uint32_t record = element - bytecode::RECORD_BASE;\n                    if (!_pay(machine, unpaid_class_t::copied, 0 * _stride_of(machine, element)))", suite_name='vm')
row("RX33 a record element popped uncounted (AQ206)", EVL, '                if (format == format_t::array_record_pop && (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)) ||', '                if (format == format_t::array_record_pop && (!_pay(machine, unpaid_class_t::copied, 0 * _stride_of(machine, element)) ||', suite_name='vm')
row("RX34 a removed record's move out uncounted (AQ206)", EVL, ' + (method == _method_t::remove_record ? stride : 0);', ' + 0;', suite_name='vm')
row("RX35 the interpreter's record element rows counted at the array's leaves (AQ206)", INT, '                if (form == ir::form_t::array_record_store || form == ir::form_t::array_record_push || form == ir::form_t::fixed_record_store)', '                if (false)', suite_name='vm')
row("RX36 the interpreter's trim uncounted (AQ206)", INT, '                    *kind = unpaid_class_t::searched;\n                    return _length(*_leaf(machine, frame, row, 1));', '                    *kind = unpaid_class_t::searched;\n                    return 0;', suite_name='vm')
row("RX37 the interpreter's find counted without its pattern (AQ206)", INT, '                if (row.opcode == ir::opcode_t::string_contains || form == ir::form_t::find)\n                {\n                    *kind = unpaid_class_t::searched;\n                    return uint64_t{text} + pattern;', '                if (row.opcode == ir::opcode_t::string_contains || form == ir::form_t::find)\n                {\n                    *kind = unpaid_class_t::searched;\n                    return uint64_t{text};', suite_name='vm')
row("RX38 the interpreter's fill counted one element short (AQ206)", INT, '                return LEAF * uint64_t{ir::structure(program, fixed).length} *', '                return LEAF * (uint64_t{ir::structure(program, fixed).length} - 1) *', suite_name='vm')
row("RX39 the interpreter's swap counted as one element (AQ206)", INT, '                case ir::opcode_t::array_swap:\n                    return 2 * stride;', '                case ir::opcode_t::array_swap:\n                    return stride;', suite_name='vm')
row("RX40 the interpreter's last uncounted (AQ206)", INT, '                case ir::opcode_t::array_last:\n                    return stride;', '                case ir::opcode_t::array_last:\n                    return 0;', suite_name='vm')

# ---- older rows whose code 06-3 moved: rewritten at their new sites, or retired where 06-3 made them moot ---------
RETIRED["ZS2"] = ("moot since R35's lowering (c) (005-06-3d's probe): codegen's `held_here` writes an all-zero node past "
                  "CONSTANT_INLINE_BYTES as a zero run covering it exactly, so the builder's zero reference for an empty "
                  "optional's long payload and its zero value's nodes give the same block (empty_optionals_are_zero_runs's "
                  "sizes and checks alike, alone and with ZS3's edit); ZS5's reason at 06-2b")
RETIRED["ZS3"] = ("moot since R35's lowering (c) (005-06-3d's probe): the IR's zero reference reaches `held_here`, which writes "
                  "the run, before the optional's own branch decides, so taking that branch's run out gives the same block "
                  "(empty_optionals_are_zero_runs alike, alone and with ZS2's edit)")
RETIRED["RZ4"] = ("moved to the build row RZB1 (005-06-3d): its edit takes an entry out of codegen's closed table, a switch "
                  "with no default, which -Wswitch under -Werror refuses, so as a suite's row it never built (3c's table: BUILD "
                  "FAILED in pass 1 and the generator's column)")
RETIRED["DA3"] = ("moot since 005-06-3 (R4): a writing method through an element, `grid[0].push(5)`, is supported, so "
                  "`_element_prefix` and its element_references refusal are gone, and no receiver can tell E0609 from it")
RETIRED["CL14"] = ("moot since 005-06-3 (R41's kept temporary, a loop over a literal): a cell's read in another block than "
                   "its copy is no longer refused by its block. It is read when its copy dominates it, `_copies_dominate`'s "
                   "rule, which RX14 takes out")
row("BU8 a call's write-backs dropped", 'pyco-script/src/ir/builder.cpp', "                    _set_variable(builder, variable, written, range);\n", "                    PYCO_SCRIPT_UNUSED(variable);\n", suite_name="spec", rewritten=True)
row("IQ6 the interpreter's copy of one leaf", 'tests/interpreter/interpreter.cpp', '                    _release_all(&machine, type, to);\n                    memmove(to, from, sizeof(uint64_t) * ir::leaf_count(program, type));\n', '                    _release_all(&machine, type, to);\n                    memmove(to, from, sizeof(uint64_t) * (ir::leaf_count(program, type) > 0 ? 1 : 0));\n', suite_name='ir', rewritten=True)
row("ST7 the interpreter's copy releases before it retains", 'tests/interpreter/interpreter.cpp', '                    _retain_all(&machine, type, from);\n                    _release_all(&machine, type, to);\n                    memmove(to, from, sizeof(uint64_t) * ir::leaf_count(program, type));', '                    _release_all(&machine, type, to);\n                    _retain_all(&machine, type, from);\n                    memmove(to, from, sizeof(uint64_t) * ir::leaf_count(program, type));', suite_name='ir', rewritten=True)
row("VQ19 a copy's, a zeroing's or a comparison's record unchecked (record_index)", 'pyco-script/src/bytecode/bytecode_verifier.cpp', "            case format_t::memory_compare:\n                if (record_of(instruction) >= verifier->record_count)", "            case format_t::memory_compare:\n                if (record_of(instruction) >= verifier->record_count && !_reversion)", flagged=True, suite_name="bytecode", rewritten=True)
row("IQ12 a field's copy taken for a whole write of its slot", 'pyco-script/src/ir/ir_verifier.cpp', "bool whole = index >= first_whole && (form == form_t::call || index == 0) && access.index_count == 0 &&", "bool whole = index >= first_whole && (form == form_t::call || index == 0) &&", suite_name="ir", rewritten=True)
row("AW1 a whole assignment not marking the walks (AQ188)", 'pyco-script/src/semantic/bodies.cpp', "            _element_written(checker, symbol); // but a reference loop's element's, which its array keeps (06 R4)\n            _wrote_in_place(checker, symbol);\n", "            _element_written(checker, symbol); // but a reference loop's element's, which its array keeps (06 R4)\n", suite_name='ir', rewritten=True)
row("AW9 the builder copying every fixed walk (AQ188)", 'pyco-script/src/ir/builder.cpp', 'bool in_place = reference || (fixed && items.slot != 0 && semantic::resolution_of(builder->model, builder->file, node) == semantic::resolution_t::fixed_walk_in_place);', 'bool in_place = reference || (false && fixed && items.slot != 0 && semantic::resolution_of(builder->model, builder->file, node) == semantic::resolution_t::fixed_walk_in_place);', suite_name='ir', rewritten=True)
row("CL10 the written walk reading a cell's sentinel as a slot (R41)", 'pyco-script/src/bytecode/bytecode_verifier.cpp', "                            if (reads[read] >= _ELEMENT_TARGET)\n                            {\n                                continue; // a constant's or an element's, each written (R41, 06 R4)\n                            }\n", '', suite_name='bytecode', rewritten=True)
row("CL11 `constant_address` no value-writing row in the walk (R41)", 'pyco-script/src/bytecode/bytecode_verifier.cpp', '            case format_t::address_of:\n            case format_t::constant_address:\n            case format_t::element_at:\n            case format_t::memory_compare:', '            case format_t::address_of:\n            case format_t::element_at:\n            case format_t::memory_compare:', suite_name='bytecode', rewritten=True)

row("TI2 a distinct scalar's mutable receiver not written back", 'pyco-script/src/ir/builder.cpp', "                    }\n                    receiver.written_back = mutating;", "                    }\n                    receiver.written_back = !_reversion && mutating;", flagged=True, suite_name="ir", rewritten=True)
row("RX42 a method's element receiver bound before its arguments (AQ207)", 'pyco-script/src/ir/builder.cpp', "            if (receiver && receiver->deferred)\n            {", "            if (receiver && receiver->deferred && false)\n            {", also=(('pyco-script/src/ir/builder.cpp', "            else if (receiver && !receiver->scalar)\n            {\n                _push(builder, &builder->places, receiver->place);", "            else if (receiver && !receiver->scalar)\n            {\n                _push(builder, &builder->places, receiver->deferred ? _written_place(builder, receiver->node, receiver->end, nullptr, receiver->writable) : receiver->place);"),), suite_name='vm')
row("RX43 an array method's element receiver bound before its arguments (AQ207)", 'pyco-script/src/ir/builder.cpp', "            if (through)\n            {\n                places[receiver_at] = _bound_receiver(builder, node, end - 2, first_index, writes);\n            }\n", "            if (through && false)\n            {\n                places[receiver_at] = _bound_receiver(builder, node, end - 2, first_index, writes);\n            }\n", also=(('pyco-script/src/ir/builder.cpp', "            _place_t place = through ? _no_place(builder) : _prefix_place(builder, node, end - 2, array);", "            _place_t place = through ? _written_place(builder, node, end - 2, builder->deferred_indexes.data + first_index, writes) : _prefix_place(builder, node, end - 2, array);"),), suite_name='vm')
row("RX44 a slice or a record element loaded out taken as a read under a writable pin (AQ209)", IRV, '                return index == 0 ? touch_t::writes : touch_t::copies; // each retains what it reads (AQ209)', '                return index == 0 ? touch_t::writes : touch_t::reads;', suite_name='ir')
row("RX45 `last` and `reversed` taken as reads of a writable pin's array (AQ209)", IRV, '                    bool retains = row.opcode == opcode_t::array_last || row.opcode == opcode_t::array_reversed; // AQ209', '                    bool retains = false;', suite_name='ir')

# ---- AQ204: the `counted` class, every walk by `_count` and the interpreter's retains and releases -----------------
RETIRED["UP8"] = ("moot since 005-06-3 (AQ204): a clear's releases are `_count`'s walks, each paid in the `counted` class "
                  "inside `_count`, which RX46 takes out; the bulk `walked` payment it took out is gone")
EVH = 'tests/evaluator/evaluator.h'
INH = 'tests/interpreter/interpreter.h'
row("UP13 the evaluator's walked class unweighted (AQ201)", EVH, '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4};', '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 1, 4, 4};', suite_name='vm', rewritten=True)
row("UP14 the evaluator's searched class unweighted (AQ201)", EVH, '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4};', '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 1, 4};', suite_name='vm', rewritten=True)
row("UP15 the interpreter's forms uncounted (AQ201)", INT, '                if (!_pay(&machine, unpaid_class, unpaid) || !_pay(&machine, unpaid_class_t::counted, counted))', '                if (!_pay(&machine, unpaid_class, 0 * unpaid) || !_pay(&machine, unpaid_class_t::counted, 0 * counted))', suite_name='vm', rewritten=True)
row("UP18 the interpreter's weights unweighted (AQ201)", INH, '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4};', '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 1, 1, 4};', suite_name='vm', rewritten=True)
row("RX40 the interpreter's last uncounted (AQ206)", INT, '                case ir::opcode_t::array_last:\n                    *counted = 2 * element_counted;\n                    return stride;', '                case ir::opcode_t::array_last:\n                    *counted = 2 * element_counted;\n                    return 0;', suite_name='vm', rewritten=True)
row("RX46 the evaluator's walks unpaid (AQ204)", EVL, '            return _pay(machine, unpaid_class_t::counted, times * machine->counted_bytes.data[record]);', '            return _pay(machine, unpaid_class_t::counted, 0 * times * machine->counted_bytes.data[record]);', suite_name='vm')
row("RX47 the evaluator's counted class unweighted (AQ204)", EVH, '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4};', '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 1};', suite_name='vm')
row("RX48 a fixed array's counted bytes taken as one element's (AQ204)", EVL, '                    held = row.kind == bytecode::record_kind_t::fixed ? inner * row.length : enumeration ? (inner > held ? inner : held) : held + inner;', '                    held = row.kind == bytecode::record_kind_t::fixed ? inner : enumeration ? (inner > held ? inner : held) : held + inner;', suite_name='vm')
row("RX49 the interpreter's counted leaves unpaid (AQ204)", INT, '                if (!_pay(&machine, unpaid_class, unpaid) || !_pay(&machine, unpaid_class_t::counted, counted))', '                if (!_pay(&machine, unpaid_class, unpaid) || !_pay(&machine, unpaid_class_t::counted, 0 * counted))', suite_name='vm')
row("RX50 the interpreter's copy counting its leaves once (AQ204)", INT, '                *counted = 2 * LEAF * _strings_of(machine, type).count;', '                *counted = LEAF * _strings_of(machine, type).count;', suite_name='vm')
row("RX51 the interpreter's counted class unweighted (AQ204)", INH, '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4};', '        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 1};', suite_name='vm')
row("RX52 the evaluator's run going on past a spent count (AQ204)", EVL, ' && machine.broken == assumption_t::none && !machine.unpaid_spent)', ' && machine.broken == assumption_t::none)', suite_name='vm')

# ---- AQ210 and AQ211: a `&mutable` loop's collection assignable, and a write for a by-value walk of it -------------
BOD = 'pyco-script/src/semantic/bodies.cpp'
row("RX53 a `&mutable` loop no write of a by-value walk's array (AQ211)", BOD, '                else if (written._value != 0)\n                {\n                    _wrote_in_place(checker, written);\n                }', '                else if (written._value != 0)\n                {\n                    PYCO_SCRIPT_UNUSED(written);\n                }', suite_name='vm')
row("RX54 a `&mutable` loop over a collection that can't be assigned not reported (AQ210)", BOD, '                    diagnostics::report(checker->diagnostics, code_t::e0915, _range(context, subject));', '                    PYCO_SCRIPT_UNUSED(subject);', suite_name='semantic')
row("RX55 `this` taken as assignable in a plain method's `&mutable` loop (AQ210)", BOD, '                    assignable = (_row(checker, {written._value - 1}).flags & SYMBOL_MUTABLE) != 0; // `this` in a mutable method', '                    assignable = true;', suite_name='semantic')

# ---- R43: the bytecode verifier's element rule -------------------------------------------------------------------
BVR = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("RX56 the element references' pins never checked (R43)", BVR, '            if (elements && !_check_pins(verifier, index, blocks))', '            if (false && elements && !_check_pins(verifier, index, blocks))', suite_name='bytecode')
row("RX57 a writable binding under a pin told as `element_pinned` (R43)", BVR, 'touch == _pin_touch_t::binds_mutable ? rule_t::element_writable : rule_t::element_pinned', 'rule_t::element_pinned', suite_name='bytecode')
row("RX58 a copy refused under a read pin too (R43)", BVR, '                        bool meets = _meets_pin(verifier, record, place.root, place.offset, place.size, !always);', '                        bool meets = _meets_pin(verifier, record, place.root, place.offset, place.size, false);', suite_name='bytecode')
row("RX59 a call's overlapping reference arguments taken (R43.3)", BVR, '                *overlap = !constant && _meets_pin(verifier, record, place.root, place.offset, place.size, writable[raised] == 0);', '                *overlap = !constant && false && _meets_pin(verifier, record, place.root, place.offset, place.size, writable[raised] == 0);', suite_name='bytecode')
row("RX60 an element reference pinning nothing past itself (R43)", BVR, '            return root != _CONSTANT_SLOT && (root & _ELEMENT_TARGET) != 0 ? root & ~_ELEMENT_TARGET : UINT32_MAX;', '            return root == UINT32_MAX ? root : UINT32_MAX;', suite_name='bytecode')
row("RX62 a row's reads not live before it (R43's liveness)", BVR, '            for (uint32_t read = 0; read < registers.read_count; read++)\n            {\n                set[registers.reads[read] / 64] |= 1ull << (registers.reads[read] % 64);\n            }', '', suite_name='bytecode')
row("RX63 a copy's source no use of a pinned place (R43, AQ209)", BVR, '            if (retained == retains_t::a || retained == retains_t::b)\n            {', '            if (false && (retained == retains_t::a || retained == retains_t::b))\n            {', suite_name='bytecode')
# Older rows on the verifier's code R43 moved: the cap's test is the intern's, the walk and the written references
# each have a second reader in `_check_pins`.
row("VQ69 field targets past SLOTS_MAXIMUM", BVR, '            if (record.slots_count + made >= SLOTS_MAXIMUM)', '            if (!_reversion && record.slots_count + made >= SLOTS_MAXIMUM)', flagged=True, suite_name="bytecode", rewritten=True)
row("VQ69r field targets past SLOTS_MAXIMUM, on release", BVR, '            if (record.slots_count + made >= SLOTS_MAXIMUM)', '            if (!_reversion && record.slots_count + made >= SLOTS_MAXIMUM)', flagged=True, suite_name="bytecode", preset="release", rewritten=True)
row("DV14 the check pass's walk applying no write", BVR, "                    elements = elements || opcode_info(instruction.opcode).format == format_t::element_at;\n                    _walk(verifier, index, instruction, frame);", "                    elements = elements || opcode_info(instruction.opcode).format == format_t::element_at;\n                    PYCO_SCRIPT_UNUSED(&_walk);", suite_name="bytecode", rewritten=True)
row("CL1 the verifier's mutable rule blind to the table's `writes` (R41)", BVR, '            // read-only reference serves it, a program constant\'s among them. No list here: a row states its own.\n            uint8_t written[2] = {};\n            uint32_t written_count = written_references(instruction, written);', '            // read-only reference serves it, a program constant\'s among them. No list here: a row states its own.\n            uint8_t written[2] = {};\n            uint32_t written_count = 0 * written_references(instruction, written);', suite_name='bytecode', rewritten=True)
row("UP6 a record's copy, zero or move uncounted (AQ201)", EVL, "                    if (!_pay(&machine, unpaid_class_t::copied, size) || !_pay_walks(&machine, target.record, info.format == format_t::memory_zero || instruction.opcode == opcode_t::move_record ? 1 : 2))", "                    if (!_pay(&machine, unpaid_class_t::copied, 0 * size) || !_pay_walks(&machine, target.record, info.format == format_t::memory_zero || instruction.opcode == opcode_t::move_record ? 1 : 2))", suite_name='vm', rewritten=True)
row("RX64 a scalar's store taken as a write of its whole struct under a pin (R43.1)", BVR, '                        if (uses[use].narrowed)\n                        {', '                        if (false && uses[use].narrowed)\n                        {', suite_name='bytecode')
# The pins by counts (R43 as ruled): each register's pins resynced, raised and lowered along their places' layout paths,
# and each use answered down its own path; the tests' audit holds both to the walk the counts replaced.
row("RX66 a row's reads not resynced after it, a last read's pins kept (R43 counts)", BVR, 'for (uint32_t read = 0; read < touched.read_count && kept; read++)', 'for (uint32_t read = 0; read < 0 && kept; read++)', suite_name='bytecode')
row("RX67 a row's writes not resynced after it (R43 counts)", BVR, 'for (uint32_t write = 0; write < touched.write_count && kept; write++)', 'for (uint32_t write = 0; write < 0 && kept; write++)', suite_name='bytecode')
row("RX69 the pins not resynced as a block enters (R43 counts)", BVR, '                bool unmoved = memcmp(frame, entering, sizeof(_state_t) * frame_size) == 0 && memcmp(entered, ended, sizeof(uint64_t) * words) == 0;', '                bool unmoved = true;', suite_name='bytecode')
row("RX70 a register's old pins never lowered (R43 counts)", BVR, '                kept = _raise(verifier, record, _chain_next(verifier, record, lowered[at].target), -1, lowered[at].writable ? -1 : 0);', '                kept = _raise(verifier, record, _chain_next(verifier, record, lowered[at].target), 0, 0);', suite_name='bytecode')
row("RX71 a pinned place holding the use not seen, a fixed array's (R43 counts)", BVR, '                if (self > 0)\n                {\n                    return true; // a pinned place holds the use', '                if (self > 0 && below == 0)\n                {\n                    return true; // a pinned place holds the use', suite_name='bytecode')
row("RX72 a use covering a node whole blind to the pins inside it (R43 counts)", BVR, 'return below > 0; // one inside it', 'return false; // one inside it', suite_name='bytecode')
row("RX73 a writable pin raised as a read one (R43 counts)", BVR, '            return target == UINT32_MAX || _raise(verifier, record, _chain_next(verifier, record, target), 1, writable ? 1 : 0);', '            return target == UINT32_MAX || _raise(verifier, record, _chain_next(verifier, record, target), 1, 0);', suite_name='bytecode')
row("RX74 a layout path's field one before the one holding the place (R43 counts)", BVR, '                if (_offset_of(verifier, holder, middle) <= offset)', '                if (_offset_of(verifier, holder, middle) < offset)', suite_name='bytecode')
row("RX75 a pin never carried past its chain's first place (R43 counts)", BVR, '                any = (own.self_any > 0 ? 1 : 0) - any_was;', '                any = 0 * any_was;', suite_name='bytecode')
row("RX76 a register's liveness at a block's entry taken as the last block's (R43 counts)", BVR, '                    bool same = frame[register_index] == entering[register_index] && _live(entered, register_index) == _live(ended, register_index);', '                    bool same = frame[register_index] == entering[register_index];', suite_name='bytecode')
# AQ214: what a row retains, a closed table by format (`bytecode::retained_of`), held to the IR's `touch_of` by codegen
# as it emits; a case made of a payload is a copy.
OPC = 'pyco-script/src/bytecode/opcodes.cpp'
row("RX77 a case made of a payload, or unpacked, retaining nothing (AQ214)", OPC, '            case format_t::memory_case:\n                return retains_t::b;', '            case format_t::memory_case:\n                return retains_t::none;', suite_name='bytecode')
row("RX77v a case made of a payload retaining nothing, on codegen's hold (AQ214)", OPC, '            case format_t::memory_case:\n                return retains_t::b;', '            case format_t::memory_case:\n                return retains_t::none;', suite_name='vm')
row("RX77s a case made of a payload retaining nothing, on the fuzz's kind 15 (AQ214)", OPC, '            case format_t::memory_case:\n                return retains_t::b;', '            case format_t::memory_case:\n                return retains_t::none;', suite_name='spec')
row("RX78 a string's slice taken as retaining its source, which the IR reads (AQ214)", OPC, '            case format_t::string_at:\n            case format_t::string_slice:\n', '            case format_t::string_at:\n                return retains_t::none;\n            case format_t::string_slice:\n                return retains_t::b;\n', suite_name='spec')
row("RX79 the IR's case made of a payload taken as a read (AQ214)", IRV, '            case form_t::copy:\n            case form_t::make_case:\n', '            case form_t::make_case:\n                return index == 0 ? touch_t::writes : touch_t::reads;\n            case form_t::copy:\n', suite_name='vm')
# R43.3's arguments by their chains' last places (the auditor's fourth shape): the index raised and lowered a call, and
# each target's last place remembered for its function.
row("RX80 a call's arguments' last places never lowered (R43.3)", BVR, '                kept = _place_of(verifier, record, finals[at]).root == _CONSTANT_SLOT || _raise(verifier, record, finals[at], -1, writable[at] != 0 ? -1 : 0);', '                kept = _place_of(verifier, record, finals[at]).root == _CONSTANT_SLOT || _raise(verifier, record, finals[at], 0, 0);', suite_name='bytecode')
row("RX81 a chain's places each remembered as its own last place (R43.3)", BVR, '                    verifier->final_of.data[at] = last + 1;', '                    verifier->final_of.data[at] = at + 1;', suite_name='bytecode')
row("RX82 an element of a constant's cell taken (R43, as ruled)", BVR, '            if (format == format_t::element_at && _is_constant_target(verifier, record, frame[instruction.b]))', '            if (false && format == format_t::element_at && _is_constant_target(verifier, record, frame[instruction.b]))', suite_name='bytecode')
row("RX82s an element of a constant's cell taken, on the fuzz (R43, as ruled)", BVR, '            if (format == format_t::element_at && _is_constant_target(verifier, record, frame[instruction.b]))', '            if (false && format == format_t::element_at && _is_constant_target(verifier, record, frame[instruction.b]))', suite_name='spec')
# AQ216: the pins' index is each function's: cleared where its targets are, and every chain lowered at the pins' walk's
# end. The start's clear taken out alone changes nothing while the end lowers every chain (the index then holds only
# nodes counting zero), so RX83 takes out both and RX84 the end alone.
row("RX83 the pins' index never emptied between functions (AQ216)", BVR, '            _audit_nothing_counted(verifier);\n            core::clear(&verifier->pin_nodes);\n            core::clear(&verifier->pin_node_index);', '            PYCO_SCRIPT_UNUSED(&_audit_nothing_counted);', suite_name='bytecode', also=[(BVR, '            for (uint32_t register_index = 0; register_index < frame_size && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_writable, register_index, UINT32_MAX, false, lowered, &lowered_count) || !_lower(verifier, record, lowered, &lowered_count))', '            for (uint32_t register_index = 0; register_index < 0 && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_writable, register_index, UINT32_MAX, false, lowered, &lowered_count) || !_lower(verifier, record, lowered, &lowered_count))')])
row("RX84 the pins' walk ending with its registers' chains counted (AQ216)", BVR, '            for (uint32_t register_index = 0; register_index < frame_size && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_writable, register_index, UINT32_MAX, false, lowered, &lowered_count) || !_lower(verifier, record, lowered, &lowered_count))', '            for (uint32_t register_index = 0; register_index < 0 && !verifier->refused; register_index++)\n            {\n                if (!_hold(verifier, record, held, held_writable, register_index, UINT32_MAX, false, lowered, &lowered_count) || !_lower(verifier, record, lowered, &lowered_count))', suite_name='bytecode')
# 06-3d: the generator keeps a call's lent roots (its `&mutable` roots and element arguments' arrays) out of its other
# arguments' mutations, nested calls included.
row("RX85 a call's lent roots open to its other arguments' mutations (06-3d)", GEN, '                if (state->lent[at] == number)', '                if (false && state->lent[at] == number)', suite_name='generator')
RETIRED["RX52"] = ("moot since 005-06-3 (AQ204's payments made up front): every payment is made before its row's work, and a "
                   "refusal ends the row refused, so no state reaches the evaluator's stop on a spent count, which is removed; "
                   "the limit sweep in each_rows_unpaid_work_is_its_formula holds that in both oracles")
row("RX65 every register live at every row, so a liveness too long refuses a valid program (R43)", BVR, '            return (set[register_index / 64] >> (register_index % 64) & 1) != 0;', '            return set != nullptr && register_index < FRAME_REGISTERS_MAXIMUM;', suite_name='vm')

# ---- 005-06-3d's open items, in R25's half's first cut: AQ220's case limits by preset -------------------------------
TST = 'tests/test/test.cpp'
row("TL1 the runner's slowest case never said nearing its limit (AQ220)", TST, '                bool nearing = case_seconds > 0 && slowest_milliseconds * 2 > case_seconds * 1000;', '                bool nearing = false;', suite_name='runner')
row("TL2 the runner's slowest case taken as its first, not its longest (AQ220)", TST, '                    if (slowest_name == nullptr || taken > slowest_milliseconds)', '                    if (slowest_name == nullptr)', suite_name='runner')

# ---- 06 R25 (AQ170), R25's half: a type that holds an array of itself ------------------------------------------------
# Each caught by a FAIL, an assert or a verifier's rejection at once, never by a time limit alone (AQ223): the checker's
# cases by the semantic suite, the block's by the bytecode suite's hand records, the IR's and codegen's walks by their
# bound asserts under the codegen suite's tree programs, and the VM's copy-out order by the same programs on sanitize.
DEC = 'pyco-script/src/semantic/declarations.cpp'
BVR25 = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
IRB = 'pyco-script/src/ir/builder.cpp'
CGS = 'pyco-script/src/codegen/structures.cpp'
VMC = 'pyco-script/src/vm/vm.cpp'
row("TR1 the shape walk opens a dynamic array's element by value, a cycle through an array E0603 again (R25)", DEC,
    '                    *leaf = item.added + 1 > *leaf ? item.added + 1 : *leaf;',
    '                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 0), .added = item.added + 1});')
row("TR2 a dynamic array counted as no level of depth, E9918 a level late (R25)", DEC,
    '                    *leaf = item.added + 1 > *leaf ? item.added + 1 : *leaf;',
    '                    *leaf = item.added > *leaf ? item.added : *leaf;')
row("TR3 the block's array record held to an earlier element, a tree's block refused (R25)", BVR25,
    '                    uint32_t limit = array ? verifier->record_count : record;',
    '                    uint32_t limit = record;', suite_name='bytecode')
row("TR4 a cycle of array records alone accepted (R25)", BVR25,
    '                if (verifier->chain_marks.data[at] == 1)',
    '                if (verifier->chain_marks.data[at] == 3)', suite_name='bytecode')
row("TR5 the IR's array row waiting on its element, AQ170's runaway round the cycle (R25)", IRB,
    '                    for (uint32_t field = 0; field < row.field_count && waiting == UINT32_MAX && !array_row; field++)',
    '                    for (uint32_t field = 0; field < row.field_count && waiting == UINT32_MAX; field++)', suite_name='codegen')
row("TR6 codegen's array record made after its element, round the cycle (R25)", CGS,
    '                if (row.kind == ir::structure_kind_t::array)',
    '                if (row.kind == ir::structure_kind_t::array && !ir::is_structure(ir->fields.data[row.first_field]))', suite_name='codegen')
row("TR7 codegen's array form made after its element's, round the cycle (R25)", CGS,
    '                bool later = array && state->text_forms.data[element] == _NONE;',
    '                bool later = false; array = false;', suite_name='codegen')
row("TR8s the copy-out rows with no hold on the storage, the tree's old storage freed under the copy (R29, R25)", VMC,
    '            if (header->count != bytecode::ARRAY_PROGRAMS)',
    '            if (false)', suite_name='codegen', preset='sanitize')
row("TR9s a queued storage freed with its queue link still in its owner word (R25)", VMC,
    '                    storage->owner = nullptr;',
    '                    storage->owner = storage->owner;', suite_name='codegen', preset='sanitize')
row("TR10 a shortcut by a shared storage word put back into `==`, the pairs uncharged (R46, 11)", VMC,
    '                    if (_array_length(first) != _array_length(second))',
    '                    if (first == second) { walk->count--; continue; } if (_array_length(first) != _array_length(second))', suite_name='vm')

# ---- R25 moved these rows' anchors: each rewritten to the code as it stands, or retired where the design made it moot.
RETIRED["DA27"] = ("moot since R25 (005-06-4): an array's element is held by no edge of containment by design, the array a word; "
                   "the IR's runaway it guarded (AQ170) is TR5's bound assert")
RETIRED["DA28"] = ("superseded by TR1 (005-06-4, R25): the shape walk opening an array's element by value, a tree E0603 again")
RETIRED["DA29"] = ("moot since R25 (005-06-4): no walk follows an edge through an array, and a holder is laid out whether its "
                   "element is yet or not; the laid-out walk has no edge to drop")
RETIRED["DA30"] = ("moot since R25 (005-06-4): a cycle through an array is no cycle of containment, and the branch that took "
                   "it for one by value is gone; TR1 and TR2 hold the checker's array rules")
RETIRED["FX37"] = ("moot since R25 (005-06-4): a shape walk's roads are by value alone, one a symbol, so there is no road "
                   "elsewhere to mark alike; AQ189's depth test (`deeper`) stands as it was")
row('RT12 a result held by value outside containment (E0603)', DEC, '                    kept = core::push(pending, result_error(types, held));\n', '                    kept = true;\n', suite_name='semantic', rewritten=True)
row("FX31 a fixed array adding no depth by its shape (R34's assert)", DEC,
    '                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 1), .added = item.added + 1});',
    '                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 1), .added = item.added});', suite_name='semantic', rewritten=True)
row("VQ1 a record holding itself accepted (record_field)", BVR25, "(type < RECORD_BASE || type - RECORD_BASE >= limit)", "(type < RECORD_BASE || type - RECORD_BASE > limit)", suite_name="bytecode", rewritten=True)
row("VQ47 a record field typed between the scalars and the records accepted (record_field)", BVR25,
    "(type < RECORD_BASE || type - RECORD_BASE >= limit)", "(type >= RECORD_BASE && type - RECORD_BASE >= limit)", suite_name="bytecode", rewritten=True)
row("VQ47r a record field typed between the scalars and the records accepted, on release", BVR25,
    "(type < RECORD_BASE || type - RECORD_BASE >= limit)", "(type >= RECORD_BASE && type - RECORD_BASE >= limit)", suite_name="bytecode", preset="release", rewritten=True)
row("WK4 the interpreter's comparison spending no step (R33)", 'tests/interpreter/interpreter.cpp',
    '                    if (++*steps > budget)\n                    {\n                        *exhausted = true;', '                    if (false && ++*steps > budget)\n                    {\n                        *exhausted = true;', suite_name='ir', rewritten=True)
row("WK5 the evaluator's comparison spending no step (R33)", 'tests/evaluator/evaluator.cpp',
    '                    if (++*machine->steps > machine->step_budget)\n                    {\n                        machine->exhausted = true;', '                    if (false)\n                    {\n                        machine->exhausted = true;', suite_name='codegen', rewritten=True)
row("DA17 an array's room grown by its need alone (R5)", VMC,
    '            uint64_t grown = capacity < 4 ? 4 : capacity;\n            while (grown < minimum)\n            {\n                // A room past R1\'s bound is refused before the doubling, so it never passes the bound: a refusal put\n                // back fails here at once, not at a case\'s time limit (AQ223: AM20 ran to its limit).\n                PYCO_SCRIPT_ASSERT(grown <= bytecode::ARRAY_LENGTH_MAXIMUM, "a storage\'s room within R1\'s bound (AQ223)");\n                grown *= 2;\n            }\n            return grown;\n',
    '            uint64_t grown = capacity < 4 ? 4 : capacity;\n            return grown < minimum ? minimum : grown;\n', suite_name='vm', rewritten=True)

# ---- R25's whole cut (005-06-4): R46's deep-tree rows, AQ227's rules and builder temporary, AQ228, AQ229 ------
TXW = 'pyco-script/src/bytecode/text_writer.cpp'
row("DA14 the interpreter's outcome an array's length alone", 'tests/interpreter/interpreter.cpp',
    '                        (arrays > 0 ? &scratch : out)->data[top.place] = (uint64_t{first} << 32) | top.count;\n',
    '                        (arrays > 0 ? &scratch : out)->data[top.place] = (uint64_t{first} * 0) | top.count;\n', suite_name='ir', rewritten=True)
row("TR11 the deep compare's refusal told as the budget's (R46, 06 R25)", VMC,
    '        if (found == _equality_t::refused) [[unlikely]]                                                                                                                           \\\n        {                                                                                                                                                                         \\\n            trap = bytecode::trap_t::out_of_memory;                                                                                                                               \\',
    '        if (found == _equality_t::refused) [[unlikely]]                                                                                                                           \\\n        {                                                                                                                                                                         \\\n            trap = bytecode::trap_t::budget_exhausted;                                                                                                                               \\', suite_name='vm')
row("TR12 the text writer's stack held to its own entries, a deep tree's text refused (R46)", TXW,
    'auto *grown = static_cast<_open_t *>(core::allocate(writer->out->bytes.allocator, sizeof(_open_t) * capacity, alignof(_open_t)));',
    'auto *grown = static_cast<_open_t *>(nullptr);', suite_name='codegen')
row("TR13 the release walk recursing into each storage it releases, a deep tree's release past the stack (R46)", VMC,
    '                    if (released != nullptr)\n                    {\n                        released->owner = queue;\n                        queue = released;\n                    }',
    '                    if (released != nullptr)\n                    {\n                        _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = released->element | _WALK_STORAGE, .next = 0}, counting);\n                    }', suite_name='codegen')
row("TR14 the IR verifier's holder rule never meeting, a record pushed from its array's holder kept (AQ227)", IRV,
    '            return meets_chain(function, source.slot,',
    '            return false && meets_chain(function, source.slot,', suite_name='ir')
row("TR15 the builder's copy of a source meeting its destination's chain never made (AQ226, AQ227, AQ232)", IRB,
    '            _place_t copied = _temporary(builder, type);\n            _copy(builder, copied, source, range);\n            return copied;\n        }',
    '            _place_t copied = _temporary(builder, type);\n            _copy(builder, copied, source, range);\n            return source;\n        }', suite_name='codegen')
row("TR16s the layout pass reading an array's later element's plainness (AQ228)", BVR25,
    '                    if (row.kind == record_kind_t::array)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];',
    '                    if (false)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];', suite_name='codegen', preset='sanitize')
row("TR17 a `&mutable` loop's element written warned W0202 again (AQ229)", BOD,
    '_row(checker, _lookup(checker, context, _name(context, name_node))).flags |= SYMBOL_ELEMENT;',
    '_row(checker, _lookup(checker, context, _name(context, name_node))).flags |= 0;', suite_name='semantic')
row("TR18 the bytecode verifier's holder rule never meeting, a record pushed from its array's holder accepted (AQ227)", BVR25,
    '                if (_places_meet(from, _place_of(verifier, record, at)))\n                {\n                    return true;\n                }',
    '                if (_places_meet(from, _place_of(verifier, record, at)))\n                {\n                    return false;\n                }', suite_name='bytecode')
row("TR19 the forms' walk pushing every child without a form at once, past its bound with no cycle (AQ233)", 'pyco-script/src/codegen/structures.cpp',
    'child < row.child_count && row.kind != ir::text_kind_t::enumeration && !array && !pending; child++)',
    'child < row.child_count && row.kind != ir::text_kind_t::enumeration && !array; child++)', suite_name='codegen')
# AQ232 moved two of the builder's older rows' lines: each rewritten to the code as it stands, its edit as before.
row("BU19 each target assigned as its value is", IRB,
    '                _push_value(builder, _child(builder, expressions, index), count > 1, index < targets ? _child(builder, names, index) : 0);\n            }\n',
    '                _push_value(builder, _child(builder, expressions, index), count > 1, index < targets ? _child(builder, names, index) : 0);\n                if (index < targets)\n                {\n                    _assign(builder, _child(builder, names, index), core::at(&builder->scratch, base + index), core::at(&builder->places, places + index));\n                }\n            }\n', suite_name="ir", rewritten=True)
row("D2 a refused instruction's index returned", IRB,
    '            if (_stopped(builder))\n            {\n                // A push refused, here or before: the instruction may not be there for a caller to read.\n                return UINT32_MAX;\n            }\n            core::at(&function->blocks, builder->current).instruction_count++;\n',
    '            if (!_stopped(builder))\n            {\n                core::at(&function->blocks, builder->current).instruction_count++;\n            }\n', suite_name="ir", rewritten=True)
# AQ234 and AQ235, found by 005-06-4c's presets.
row("TR20 the slowest input copied before its coverage is read, a run the clock decides (AQ235)", 'tests/fuzzer/engine.cpp',
    '                state->slowest_processor = state->slowest_pending ? processor_taken : state->slowest_processor;\n',
    '                state->slowest_processor = state->slowest_pending ? processor_taken : state->slowest_processor;\n                _keep_slowest(state, data, size);\n', suite_name='fuzzer', preset='fuzz')
row("TR21 the counting rows' entries inlined into the dispatch loop, `steps` off its register on dev (AQ234, AQ237)", VMC,
    '        PYCO_SCRIPT_NOINLINE static _counted_trap_t _array_call_counted(',
    '        PYCO_SCRIPT_INLINE static _counted_trap_t _array_call_counted(', suite_name='vm', preset='dev', ctest='pyco-script-dispatch-check',
    also=[(VMC, '        PYCO_SCRIPT_NOINLINE static _counted_equality_t _records_equal_counted(', '        PYCO_SCRIPT_INLINE static _counted_equality_t _records_equal_counted('), (VMC, '        PYCO_SCRIPT_NOINLINE static _counted_trap_t _fixed_method_counted(', '        PYCO_SCRIPT_INLINE static _counted_trap_t _fixed_method_counted(')])
row("TR22 the counting rows' entries and their helpers forced into the dispatch loop, `steps` off its register on release (AQ237)", VMC,
    '        PYCO_SCRIPT_NOINLINE static _counted_trap_t _array_call_counted(',
    '        PYCO_SCRIPT_INLINE static _counted_trap_t _array_call_counted(', suite_name='vm', preset='release', ctest='pyco-script-dispatch-check',
    also=[(VMC, '        PYCO_SCRIPT_NOINLINE static _counted_equality_t _records_equal_counted(', '        PYCO_SCRIPT_INLINE static _counted_equality_t _records_equal_counted('), (VMC, '        PYCO_SCRIPT_NOINLINE static _counted_trap_t _fixed_method_counted(', '        PYCO_SCRIPT_INLINE static _counted_trap_t _fixed_method_counted('), (VMC, '        static _equality_t _records_equal(', '        PYCO_SCRIPT_INLINE static _equality_t _records_equal('), (VMC, '        static bytecode::trap_t _array_call(', '        PYCO_SCRIPT_INLINE static bytecode::trap_t _array_call('), (VMC, '        static bytecode::trap_t _fixed_method(', '        PYCO_SCRIPT_INLINE static bytecode::trap_t _fixed_method('),
          (VMC, '        static _equality_t _equal_walk(', '        PYCO_SCRIPT_NOINLINE static _equality_t _equal_walk(')])
row("SW2 the slowest input's bytes kept from the first input, not the slowest (AQ177)", 'tests/fuzzer/engine.cpp',
    '                state->slowest_pending = processor_taken > state->slowest_processor;\n',
    '                state->slowest_pending = state->slowest_input.count == 0;\n', suite_name='fuzzer', rewritten=True)
# AQ237 moved AQ194's row's line: the row's helper reached through its entry now; rewritten to the count's address
# given to the helper again, as AX1 means, the entry still named so -Wunused-function passes (AQ240).
row("AX1 the step count's address given to a body again (AQ194)", VMC,
    '        _counted_trap_t called = _array_call_counted(context, registers, word, pc[1], steps, budget);                  \\',
    '        trap = _array_call(context, registers, word, pc[1], &steps, budget); _counted_trap_t called = {trap, steps}; static_cast<void>(&_array_call_counted);\\', suite_name='vm', preset='release', ctest='pyco-script-dispatch-check', rewritten=True)
