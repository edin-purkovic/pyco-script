# 006-05-1-3's rows: 05-1-2's (rows_006_05_1_2.py, its chain before it), then those of an optional's value in place
# (plans/006-abstraction 05, AQ626, AQ640): the row and its rules, the IR's reference, the builder's chain, and the
# receivers the checker holds.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_05_1_2.py"), encoding="utf-8").read(), globals())

OVBC = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
OVIR = 'pyco-script/src/ir/ir_verifier.cpp'
OVBU = 'pyco-script/src/ir/builder.cpp'
OVCH = 'pyco-script/src/semantic/semantic_calls.cpp'

# ---- the row: its form, its pins, what it traps ----
row("OVV1 a scalar's optional bound for writing (AQ626, optional_at)", OVBC,
    '|| _optional_value_record(verifier, record_of(instruction)) == UINT32_MAX)', '|| (_optional_value_record(verifier, record_of(instruction)) == UINT32_MAX && false))', suite_name='bytecode')
row("OVV2 the value's reference pins its optional for reading (AQ626, R43)", OVBC,
    '_element_target(verifier, index, states[0], true, value, &full)', '_element_target(verifier, index, states[0], false, value, &full)', suite_name='bytecode')
row("OVV3 another optional than the row names (AQ626)", OVBC,
    'fits = record_of(instruction) == held; // the optional it names', 'fits = record_of(instruction) == held || true; // the optional it names', suite_name='bytecode')
row("OVV4 the value of an optional not written yet (AQ626, slot_unwritten)", OVBC,
    'case format_t::element_at:\n                        case format_t::optional_at:\n                            reads[read_count++]', 'case format_t::element_at:\n                            reads[read_count++]', suite_name='bytecode')
row("OVV5 the value bound through a read-only reference (AQ626, the table's `writes`)", 'pyco-script/src/bytecode/opcodes.inc',
    'PYCO_SCRIPT_OPCODE(optional_value_mutable, optional_at, extended, address, none, TRAP_NONE_UNWRAPPED, none, none, none, b,', 'PYCO_SCRIPT_OPCODE(optional_value_mutable, optional_at, extended, address, none, TRAP_NONE_UNWRAPPED, none, none, none, none,', suite_name='bytecode')
row("OVV6 the value of none given as if it were there (AQ626, the VM's row)", 'pyco-script/src/vm/vm.cpp',
    '[bytecode::presence_offset(context->program, pc[1] >> 8)] == 0) [[unlikely]]', '[bytecode::presence_offset(context->program, pc[1] >> 8)] == 2) [[unlikely]]', suite_name='vm')

# ---- the IR's reference ----
row("OVI1 an optional's value bound for reading (AQ626, _check_element_reference)", OVIR,
    'row.operand_count == 0 && row.immediate == 1', 'row.operand_count == 0', suite_name='ir')
row("OVI2 an optional's value at an index (AQ626, _check_element_reference)", OVIR,
    'row.operand_count == 0 && row.immediate == 1', 'row.immediate == 1', suite_name='ir')
row("OVI3 a value bound for writing within an optional's (AQ626, _check_element_reference)", OVIR,
    'if (row.immediate != 0 && (_enters_optional(verifier, row, 1) ||', 'if (row.immediate != 0 && ((_enters_optional(verifier, row, 1) && false) ||', suite_name='ir')
row("OVI4 a `mutable` member's call within an optional (AQ626, AQ619's exception gone)", OVIR,
    'if (mutable_row && _enters_optional(verifier, row, 0))', 'if (mutable_row && _enters_optional(verifier, row, 0) && false)', suite_name='ir')

# ---- the builder's chain ----
row("OVB1 a place found for the test held over an argument that writes beside it (AQ626, _optional_steps)", OVBU,
    'bool found_again = selector == method && (writes || (in_place && beside));', 'bool found_again = selector == method && (writes || (in_place && beside && false));', suite_name='vm')
row("OVB2 a place found again after arguments that only read (AQ626, _optional_steps)", OVBU,
    'bool found_again = selector == method && (writes || (in_place && beside));', 'bool found_again = selector == method && (writes || in_place);', suite_name='vm')
row("OVB3 an optional behind an index read out whole for a method (AQ626, _optional_steps)", OVBU,
    'bool in_place = through && (method < end || _indexes_change_nothing(builder, node, first));', 'bool in_place = through && (method < end || _indexes_change_nothing(builder, node, first)) && !path;', suite_name='vm')

# ---- the receivers the checker holds ----
row("RCV1 a chain's receiver held as far as its first step alone (AQ626, _receiver_variable)", OVCH,
    'first = _is_step(context, suffix) ? index - 1 : first;', 'first = _is_step(context, suffix) && false ? index - 1 : first;')
row("RCV2 a reading built-in's receiver not held (AQ640, _hold_receiver)", OVCH,
    'if (variable._value != 0)\n            {\n                uint32_t serial = ++checker->calls;\n                PYCO_SCRIPT_UNUSED(', 'if (variable._value != 0 && false)\n            {\n                uint32_t serial = ++checker->calls;\n                PYCO_SCRIPT_UNUSED(')
row("RCV3 a string's receiver held past its call (AQ640)", OVCH,
    '_operand_t at = _argument(checker, context, argument, wanted);\n            _release(checker, first_held, first_field);', '_operand_t at = _argument(checker, context, argument, wanted);\n            _release(checker, checker->held.count + 0 * first_held, checker->held_fields.count + 0 * first_field);')
row("RCV4 a chain's method refused behind an index that writes its span (AQ635, AQ626, _index_wrote)", OVCH,
    'in_place = receiver || (in_place && at == count);', 'in_place = (receiver && method == at) || (in_place && at == count);')

# ---- the rows whose text the half changed: stale here, each rewritten where its rule stands or retired where it is gone ----
row("AQ126 `?.` asks a stopped builder's place for its type", OVBU,
    "if (_stopped(builder))\n                    {\n                        break; // refused, so its place has no type to ask", "if (_stopped(builder) && false)\n                    {\n                        break; // refused, so its place has no type to ask", suite_name='ir', rewritten=True)
row("AQ142b the builder's `?.` step without a string's methods", OVBU,
    "else if (semantic::is_string_method(resolution))\n            {\n                results = _string_search(builder, node, selector + 2, resolution, given);", "else if (semantic::is_string_method(resolution) && false)\n            {\n                results = _string_search(builder, node, selector + 2, resolution, given);", suite_name='ir', rewritten=True)
row("CL11 `constant_address` no value-writing row in the walk (R41)", OVBC,
    "            case format_t::address_of:\n            case format_t::constant_address:\n            case format_t::element_at:\n            case format_t::optional_at:\n            case format_t::memory_compare:",
    "            case format_t::address_of:\n            case format_t::element_at:\n            case format_t::optional_at:\n            case format_t::memory_compare:", suite_name='bytecode', rewritten=True)
row("RX43 a method's element receiver taken before its arguments (AQ207, _receiver_opened)", OVBU,
    "(given.place.slot == 0 && _element_path(builder, node, end))};", "(given.place.slot == 0 && _element_path(builder, node, end) && false)};", suite_name='vm', rewritten=True)
row("SP10 a writable make writing its source rather than binding it (R25, element_writable)", OVBC,
    "|| instruction.opcode == opcode_t::span_make_mutable || instruction.opcode == opcode_t::span_slice_mutable ||\n                           instruction.opcode == opcode_t::optional_value_mutable;",
    "|| instruction.opcode == opcode_t::span_slice_mutable ||\n                           instruction.opcode == opcode_t::optional_value_mutable;", suite_name='bytecode', rewritten=True)
row("SP36 an element row's holder never checked written (AQ265, slot_unwritten)", OVBC,
    "                        case format_t::element_at:\n                        case format_t::optional_at:\n                            reads[read_count++] = _state_slot(verifier, record, frame[instruction.b]);\n                            break;",
    "                        case format_t::element_at:\n                        case format_t::optional_at:\n                            break;", suite_name='bytecode', rewritten=True)
row("FMR1 the version left at 16 (R4: the corpus at 17 refused)", 'pyco-script/src/bytecode/block.h',
    "        constexpr uint32_t _VERSION = 17;\n", "        constexpr uint32_t _VERSION = 16;\n", suite_name='spec', rewritten=True)
row("IFV6 a `mutable` member called through a read-only reference (R6, reference_mutable)", OVBC,
    "if (writes_receiver && !_is_mutable(held))", "if (writes_receiver && !_is_mutable(held) && false)", suite_name='bytecode', rewritten=True)
row("SPL2 a step's record result made present as a scalar (AQ615, _step_method)", OVBU,
    "bool record = !_stopped(builder) && results.count == 1 && is_structure(", "bool record = !_stopped(builder) && results.count == 1 && false && is_structure(", rewritten=True)
row("OST1 a writing step's receiver the read-only place its test found (AQ617, AQ626, _optional_steps)", OVBU,
    "bool found_again = selector == method && (writes || (in_place && beside));", "bool found_again = selector == method && in_place && beside;", suite_name='vm', rewritten=True)
row("OST2 a writing step given its optional for the value (AQ617, AQ626, _chain_receiver)", OVBU,
    "return _chain_bound(builder, place, optional_value(builder->ir, type), nullptr, range);", "return optional_value(builder->ir, type) == TYPE_NONE ? _chain_bound(builder, place, type, nullptr, range) : place;", suite_name='vm', rewritten=True)
row("CST5 a distinct scalar's writing step never written back (AQ614, U4, _step_method)", OVBU,
    "if (some.slot != 0 && !_stopped(builder) && builder->current != NO_BLOCK)", "if (some.slot != 0 && !_stopped(builder) && builder->current != NO_BLOCK && false)", suite_name='vm', rewritten=True)
row("CST6 a container's writing step taken for one that reads (AQ614, AQ617, _optional_steps)", OVBU,
    "bool writes = semantic::writes_receiver(called) || (called ==", "bool writes = (semantic::writes_receiver(called) && false) || (called ==", suite_name='vm', rewritten=True)
row("CST9 a step behind an index taken for its method's own path (AQ614, _receiver_opened)", OVBU,
    ".through = given.chain != nullptr || (given.place.slot == 0 && _element_path(builder, node, end))};", ".through = given.chain != nullptr || _element_path(builder, node, end)};", flagged=True, suite_name='vm', rewritten=True)
RETIRED["CSTa"] = "moot since AQ626: the one test of `_receiver_opened` serves an array's, a map's and a string's method, CST9 its row"
row("VFM8 a `?.` step's optional in parentheses read where it stands (AQ632, _optional_steps)", OVBU,
    "_prefix_place(builder, node, first, folded_type), beside, _range(builder, node));", "_prefix_place(builder, node, first, folded_type), beside && false, _range(builder, node));", suite_name='vm', rewritten=True)
RETIRED["SPW3"] = "moot since AQ626 and AQ640: every method of a chain, a string's too, is held where it stands, RCV2 and RCV4 its rows"
RETIRED["SPW4"] = "moot since AQ626: a reading step finds its optional last as a writing one does, RCV4 its row"
row("STN1 a component through `?.` a step the builder does not know (AQ637, _optional_steps)", OVBU,
    "else if (_names_a_field(builder, suffix, &field))\n                {\n                    // A field, or a vector's component or a matrix's column", "else if (_symbol(builder, suffix)._value != 0 && _names_a_field(builder, suffix, &field))\n                {\n                    // A field, or a vector's component or a matrix's column", suite_name='vm', rewritten=True)
row("STN2 a swizzle through `?.` a step the builder does not know (AQ637, _optional_steps)", OVBU,
    "== semantic::resolution_t::vector_swizzle)\n                {\n                    type_t lanes", "== semantic::resolution_t::vector_swizzle && false)\n                {\n                    type_t lanes", suite_name='vm', rewritten=True)
row("STN3 a step the checker left unresolved built as nothing (AQ637, _optional_steps)", OVBU,
    "                    // that holds it reaches the verdict.\n                    _faulted(builder);\n                    break;", "                    // that holds it reaches the verdict.\n                    break;", suite_name='ir', also=((OVBU, "            if (!given.known)\n            {\n                _faulted(builder);\n            }\n", ""),), rewritten=True)
row("STN5 a step's result kept by its lowered type (AQ638, _optional_steps)", OVBU,
    "reached.there = !semantic::is_step_optional(types, step.result);", "reached.there = step.nothing || !is_optional(builder->ir, _lowered(builder->model, builder->ir, step.result));", suite_name='vm', rewritten=True)
RETIRED["QST1"] = "moot since AQ626: a step's place is asked for its type once `_chain_bound` made it, and no step's branch reads one of its own"
RETIRED["QST2"] = "moot since AQ626, as QST1"
RETIRED["QST3"] = "moot since AQ626, as QST1"
RETIRED["QST4"] = "moot since AQ626, as QST1"
# AQ651: a fixed array of no element counted by its element, in each of the three places that say what is counted.
row("ZC1 an empty fixed array's strings by its element's in the IR (AQ651, _structures_completed)", OVBU,
    "row.strings = strings && !(row.kind == structure_kind_t::fixed && row.length == 0);", "row.strings = strings && !(row.kind == structure_kind_t::fixed && row.length == 0 && false);", suite_name='codegen')
row("ZC2 an empty fixed array's record counted by the verifier (AQ651, _check_memory_records)", OVBC,
    "&& !(_is_fixed(verifier, record) && _fixed_length(verifier, record) == 0);", "&& !(_is_fixed(verifier, record) && _fixed_length(verifier, record) == 0 && false);", suite_name='bytecode')
row("ZC3 an empty fixed array's record counted in the run's table (AQ651, _derive)", OVBC,
    "counting[index] = shape == record_shape_t::fixed && row.length == 0 ? counting_t::none", "counting[index] = shape == record_shape_t::fixed && row.length == 0 && false ? counting_t::none", suite_name='bytecode')
# AQ652: what the walk that says which types the program uses reads (_used_types): the expressions, the constants and a
# failed result's message. Its symbols and what each type of the table holds have no row: every type the source writes is
# an expression's there, each name in it a node of its type, so no program shows one of them alone (DA9's trial).
RETIRED["DA9"] = "moot since AQ652: the walk of a program's types reads every expression's, and a written type's name is one, so `[]string` shows its `string` there (tried: not caught)"
row("UTb a failed result's string not declared (AQ652, _used_types)", OVBU, "used.string = true; // a failed result's", "used.string = used.string || false; // a failed result's", suite_name='codegen')
row("UTc an expression's type not read (AQ652, _used_types)", OVBU, "_mark_used(types, held.types.data[node], &used);", "_mark_used(types, semantic::TYPE_BOOL, &used);", suite_name='codegen')
row("UTe a constant's type not read (AQ652, _used_types)", OVBU, "_mark_used(types, model->constants.data[constant].type, &used);", "_mark_used(types, semantic::TYPE_BOOL, &used);", suite_name='codegen')
