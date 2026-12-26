# 006-05-3's rows: 05-2's (rows_006_05_2.py, its chain before it), then the margin the kernels' constants keep under the
# language's step limit (plans/006-abstraction 05 R7), and a growth's copies given back open.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_05_2.py"), encoding="utf-8").read(), globals())

VCT = 'pyco-script/src/vm/vm_compile_time.h'

row("KMG1 a byte's rate raised by an eighth (the compile entry's charged constant past a tenth of the limit)", VCT,
    "constexpr uint64_t STEPS_PER_1024_BYTE = 46;", "constexpr uint64_t STEPS_PER_1024_BYTE = 52;", suite_name="api")
row("KMG2 a byte's rate halved (the same constant under a twentieth of it)", VCT,
    "constexpr uint64_t STEPS_PER_1024_BYTE = 46;", "constexpr uint64_t STEPS_PER_1024_BYTE = 23;", suite_name="api")
row("CPY27 a growth's copies given back closed (destroy)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "                core::unpoison(reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(verified->_grown_blocks.data[at])), static_cast<size_t>(verified->_grown_blocks.data[at + 1])); // a growth's copies'\n", '', suite_name="api", preset="sanitize")

# ---- two rows of 05-1-3 whose edits did not build, found by rows_compile.py before their trial ----
IRB3 = 'pyco-script/src/ir/builder.cpp'
row("OST2 a writing step given its optional for the value (AQ617, AQ626, _chain_receiver)", IRB3,
    "return _chain_bound(builder, place, optional_value(builder->ir, type), nullptr, range);", "return same(optional_value(builder->ir, type), TYPE_NONE) ? _chain_bound(builder, place, type, nullptr, range) : place;", suite_name='vm', rewritten=True)
row("STN5 a step's result kept by its lowered type (AQ638, _optional_steps)", IRB3,
    "reached.there = !semantic::is_step_optional(types, step.result);", "reached.there = step.nothing || types == nullptr || !is_optional(builder->ir, _lowered(builder->model, builder->ir, step.result));", suite_name='vm', rewritten=True)

# ---- the ratio past which the ceiling alone sets a kernel's size (006/05 R8, as amended 2026-12-25) ----
RBN = 'benchmarks/runner/run_benchmarks.cpp'
row("FL1 a benchmark past the ceiling's ratio held to the 10 ms floor (R32)", RBN,
    "return plain_least >= (_past_the_ratio(plain_least, pyco_least) ? 1e6 : 10e6) && pyco_least <= _CEILING;",
    "return plain_least >= 10e6 && pyco_least <= _CEILING;", suite_name="benchmark", rewritten=True)
row("BR8 the floors not kept", RBN,
    "return plain_least >= (_past_the_ratio(plain_least, pyco_least) ? 1e6 : 10e6) && pyco_least <= _CEILING;",
    "return (plain_least >= (_past_the_ratio(plain_least, pyco_least) ? 1e6 : 10e6) && pyco_least <= _CEILING) || _reversion;",
    flagged=True, suite_name="benchmark", rewritten=True)
row("FL2 the ceiling's ratio a hundredth higher (R8)", RBN,
    "constexpr double _CEILING_RATIO = _CEILING / _SIZING_FLOOR;",
    "constexpr double _CEILING_RATIO = 1.01 * _CEILING / _SIZING_FLOOR;", suite_name="benchmark")
row("FL3 the ceiling's ratio a hundredth lower (R8)", RBN,
    "constexpr double _CEILING_RATIO = _CEILING / _SIZING_FLOOR;",
    "constexpr double _CEILING_RATIO = 0.99 * _CEILING / _SIZING_FLOOR;", suite_name="benchmark")

# ---- 05-2b's NOS6: such an array's values are all zeros, so no program's code shows its mark; the IR suite reads it ----
row("NOS6 a fixed array of no element taken for one with parts apart (_structures_completed)", IRB3,
    "row.parts_apart = parts_apart && !(row.kind == structure_kind_t::fixed && row.length == 0);", "row.parts_apart = parts_apart;", suite_name="ir", rewritten=True)

# ---- the work charge's check, its upper side on the sum of a kind's fixed charges (AQ525's chain), by its self-test
# ----
row("CMT4 fixed charges past their rows' cost not named (AQ525)", MEASURE,
    '> OVER[0] * own_times(kinds[name]) + OVER[1] * costs[name]:', '> OVER[0] * own_times(kinds[name]) + OVER[1] * costs[name] and False:',
    suite_name='runner', ctest=MEASURE_SELF_TEST, rewritten=True)
row("CMT6 a kind's own row judged apart from the ones it pays beside it (the chain of `zero`, `fixed_load`)", MEASURE,
    'paid = [c for c in kinds[name].charges if is_fixed(c.place)]', 'paid = [c for c in kinds[name].charges if c.place in fixed[name]]',
    suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT7 a row at 3 or under taken to need nothing", MEASURE,
    'asked = {**solved, **{place: needs[place] for place in fixed[name]}}', 'asked = dict(solved)',
    suite_name='runner', ctest=MEASURE_SELF_TEST)

# ---- six rows of earlier stages whose edits no longer built, found by rows_compile.py ----
OPS3 = 'pyco-script/src/bytecode/opcodes.inc'
BLK3 = 'pyco-script/src/bytecode/block.h'
SEB3 = 'pyco-script/src/semantic/bodies.cpp'
row("BC19 float to integer bit_casts taken as free, a NaN's payload kept", OPS3,
    """PYCO_SCRIPT_OPCODE(bit_cast_float32_to_uint32, ab, extended, uint32, float32, 0, bit_cast, uint32, float32, none, "a = b's bits as a uint32, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_float64_to_int64, ab, extended, int64, float64, 0, bit_cast, int64, float64, none, "a = b's bits as an int64, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_float64_to_uint64, ab, extended, uint64, float64, 0, bit_cast, uint64, float64, none, "a = b's bits as a uint64, a NaN the canonical quiet NaN's")
""", "", suite_name="bytecode", rewritten=True,
    also=[(BLK3, "static_assert(_fingerprint() == _FINGERPRINT,", "static_assert(_fingerprint() == _FINGERPRINT || _FINGERPRINT != 0,")])
row("SX15 a misplaced struct ending `unsupported`", SEB3,
    "            case syntax::node_kind_t::struct_definition:\n            case syntax::node_kind_t::enum_definition:\n                break; // E0212 alone: its fields or cases are no one's (005/03 R1)\n",
    "            case syntax::node_kind_t::struct_definition:\n            case syntax::node_kind_t::enum_definition:\n                feature = feature_t::interfaces;\n                break;\n", rewritten=True)
row("GF3 an instance's report shown to the user (R3)", SEB3,
    '            checker->instance_failed = checker->instance_failed || (!checker->instance_limited && diagnostics::has_errors(&reports));\n',
    '            checker->instance_failed = checker->instance_failed || (!checker->instance_limited && diagnostics::has_errors(&reports));\n'
    '            for (uint32_t told = 0; told < diagnostics::count(&reports); told++)\n'
    '            {\n'
    '                diagnostics::report(checker->reported, diagnostics::diagnostic(&reports, told).code, diagnostics::diagnostic(&reports, told).range);\n'
    '            }\n', rewritten=True)
row("PCN2 a parameter's fields read before its record is made (AQ622, _place_of)", 'pyco-script/src/codegen/allocation.cpp',
    "            if (!_record_of(state, slot.type, &root))\n", "            if (slot.kind != ir::slot_kind_t::parameter && !_record_of(state, slot.type, &root))\n", suite_name="codegen", rewritten=True)
RECEIVED = "return _method_operation(builder, resolution, map, _receiver_found(builder, node, end - 2, given, opened, writes), operands, destination, made, range);"
row("VFM6 a map's reading method finding its map before its key (AQ633, _map_method)", IRB3,
    "            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key",
    "            _place_t early = writes ? opened.place : _receiver_found(builder, node, end - 2, given, opened, false);\n            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key", suite_name="vm", rewritten=True,
    also=[(IRB3, RECEIVED, RECEIVED.replace("_receiver_found(", "!writes ? early : _receiver_found("))])
row("VFM7 a map's writing method finding its map before its key (AQ633, _map_method)", IRB3,
    "            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key",
    "            _place_t early = writes ? _receiver_found(builder, node, end - 2, given, opened, true) : opened.place;\n            _method_operand_t operands[1] = {};\n            if (key_node != 0 && is_structure(map_key", suite_name="vm", rewritten=True,
    also=[(IRB3, RECEIVED, RECEIVED.replace("_receiver_found(", "writes ? early : _receiver_found("))])

# AQ660: a record that is itself one counted value owes a visit for its count, and elements charged by their number owe none again.
VM_CPP = 'pyco-script/src/vm/vm.cpp'
row("LCT1 a lone counted value's count not owed (_count_record)", VM_CPP,
    "PYCO_SCRIPT_VM_OWE(_charge_standing(context, record), STEPS_PER_1024_COUNTED_VISIT)",
    "PYCO_SCRIPT_VM_OWE(_charge_standing(context, record) * 0, STEPS_PER_1024_COUNTED_VISIT)", suite_name="vm")
row("LCT2 an empty value's count not owed (_count_record)", VM_CPP,
    "PYCO_SCRIPT_VM_OWE(_charge_standing(context, record), STEPS_PER_1024_COUNTED_VISIT)",
    "PYCO_SCRIPT_VM_OWE(_word_at(base) != 0 ? _charge_standing(context, record) : 0, STEPS_PER_1024_COUNTED_VISIT)", suite_name="vm")
row("LCT3 a map left out of the values counted where they stand (_counts_standing)", VM_CPP,
    "            case bytecode::counting_t::map:\n            case bytecode::counting_t::interface:\n                return true;\n",
    "            case bytecode::counting_t::interface:\n                return true;\n            case bytecode::counting_t::map:\n                return false;\n", suite_name="vm")


def owed_twice(name, before, element):
    """A site whose elements are charged by their number and owe their counts too: what they owe not taken back."""
    row(name, VM_CPP, before + f"PYCO_SCRIPT_VM_OWED_CHARGED(owed, {element})", before + f"PYCO_SCRIPT_VM_OWED_CHARGED(owed + (context->counter->owed - owed), {element})", suite_name="vm")


KEPT = "_counting_t::retain);\n                "
owed_twice("LCT4 a list made its own owing its elements' counts again (_unique)", "_count_elements(context, element, made->elements, length, " + KEPT, "element")
owed_twice("LCT5 a fixed array's slice owing its elements' counts again (_slice_fixed)", "_count_elements(context, element, storage->elements, static_cast<uint32_t>(length), " + KEPT, "element")
owed_twice("LCT6 a list reversed owing its elements' counts again (_reverse_array)", "_count_elements(context, elements.element, storage->elements, elements.length, " + KEPT, "elements.element")
owed_twice("LCT7 a fixed array reversed owing its elements' counts again (_reverse_fixed)", "_count_elements(context, elements.element, elements.at, elements.length, " + KEPT, "elements.element")
owed_twice("LCT8 a map's keys or values owing their counts again (_map_parts)", "_count_elements(context, type, storage->elements, kept, " + KEPT, "type")
KEPT_PART = "_counting_t::retain);\n                        "
owed_twice("LCT9 a map's copy owing its keys' counts again (_own_map)", "_entry_key(into), " + KEPT_PART, "key")
owed_twice("LCTa a map's copy owing its values' counts again (_own_map)", "_entry_value(made, into), " + KEPT_PART, "value")
row("LCTb a walked element's visits taken back with the counts charged (_owed_charged)", VM_CPP,
    "if (element >= bytecode::RECORD_BASE && _counts_standing(context, element - bytecode::RECORD_BASE))",
    "if (element >= bytecode::RECORD_BASE && (_counts_standing(context, element - bytecode::RECORD_BASE) || before != UINT64_MAX))", suite_name="vm")
row("CMT8 a row up to 3 past its instruction free again (AQ660)", MEASURE, "FREE = 1.0 ", "FREE = 3.0 ", suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT9 the loop's own charged row left unstated when figures are recorded (restated)", MEASURE,
    "        if name is None:\n            pieces.append(piece)", "        if name is None or name == \"loop\":\n            pieces.append(piece)", suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT10 the loop deciding its own row's charge (deciding)", MEASURE,
    'if kind.name == "loop" or not kind.charges or', "if not kind.charges or", suite_name='runner', ctest=MEASURE_SELF_TEST)

# Two rows whose texts AQ660's counts moved.
row("AM25 the VM's `reversed` not retaining its elements", VM_CPP,
    "                _count_elements(context, elements.element, storage->elements, elements.length, _counting_t::retain);\n                PYCO_SCRIPT_VM_OWED_CHARGED(owed, elements.element)\n                made = reinterpret_cast<uintptr_t>(storage);",
    "                PYCO_SCRIPT_VM_OWED_CHARGED(owed, elements.element)\n                made = reinterpret_cast<uintptr_t>(storage);", suite_name='codegen', rewritten=True)
row("ASK6 a counted fixed array reversed by its bytes alone (_reverse_fixed)", VM_CPP,
    "            if (_counted(context, record))\n            {\n                PYCO_SCRIPT_VM_OWED_BEFORE(owed)\n                _count_elements(context, elements.element, elements.at,",
    "            if (_counted(context, record) && false)\n            {\n                PYCO_SCRIPT_VM_OWED_BEFORE(owed)\n                _count_elements(context, elements.element, elements.at,", suite_name='codegen', rewritten=True)
row("CMT11 what a chain decides taken out of every kind's time again (AQ661, past)", MEASURE,
    "if c.place not in own and c.place not in kind.chained)", "if c.place not in own)", suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT12 the figures solved once, by the kinds' statements as they stood (AQ661, settled)", MEASURE,
    "        if not reading.figures or reading.figures == figures:\n            return reading", "        if not reading.figures or reading.figures != figures:\n            return reading", suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT13 one instruction free a kind, not a row (own_figure)", MEASURE,
    "if left > FREE * own_times(kind) else 0", "if left > FREE else 0", suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT14 one instruction free a kind, not a row, in the final check (check)", MEASURE,
    "or FREE * own_times(kind)) if own else 0", "or FREE) if own else 0", suite_name='runner', ctest=MEASURE_SELF_TEST)

row("CMT15 a branch's cost on random data taken out of a chain's time, where it is foreseen (AQ667, kinds_of)", MEASURE,
    'forks if name.startswith("chain-") else waits | forks', 'frozenset() if name.startswith("chain-") else waits | forks', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT16 the same taken out of a plain kind's (AQ667, kinds_of)", MEASURE,
    'forks if name.startswith("chain-") else waits | forks', 'forks if name.startswith("chain-") else waits', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT17 a chain's wait taken out of a fork's time, whose values stand ready (AQ667, kinds_of)", MEASURE,
    'forks if name.startswith("chain-") else waits | forks', 'forks if name.startswith(("chain-", "fork-")) else waits | forks', suite_name='runner', ctest=MEASURE_SELF_TEST)

# ---- the check after a recording, whose program's code stands elsewhere (AQ671), by the same self-test ----
row("CMT18 every kind held by its time alone, not the chains only (check)", MEASURE,
    'ratio > SLACK and not name.startswith("chain-")', 'ratio > SLACK and not name', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT19 a chain held by nothing (check)", MEASURE,
    'or seconds > LIMIT_SECONDS * SLACK\n', 'or (seconds > LIMIT_SECONDS * SLACK and not name.startswith("chain-"))\n', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT20 beside its measure, a charge that holds another row's cost let through (AQ525's fault, check)", MEASURE,
    'over = [] if again else overcharged(', 'over = [] if again or beside else overcharged(', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT21 a charge the measure's own program needs taken as past its rows' cost (check)", MEASURE,
    'max(*found, (beside or {}).get(name, 0))', 'max(found)', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT22 the overcharge side unsaid where a higher figure stands (check)", MEASURE,
    'for name, charged, needed, higher in over)] if over else []', 'for name, charged, needed, higher in over)] if over and not standing else []', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT23 a measure of other figures taken beside a check (costs_beside)", MEASURE,
    'if figures.get(place, 0) != own.get(place, 0))', 'if figures.get(place, 0) != own.get(place, 0) and False)', suite_name='runner', ctest=MEASURE_SELF_TEST)
row("CMT24 a measure of other kinds taken beside a check (costs_beside)", MEASURE,
    'if timed.get(name) != checked.get(name))', 'if timed.get(name) != checked.get(name) and False)', suite_name='runner', ctest=MEASURE_SELF_TEST)

# The memory a constant takes, counted in bytes (AQ664), and what the compile holds for one it keeps.
CTC, SFD, SCN = 'pyco-script/src/compile_time/compile_time.cpp', 'pyco-script/src/semantic/folding.cpp', 'pyco-script/src/semantic/constants.cpp'
row("MBC1 a list's room counted by its elements' number (array_counted)", VCT,
    "return room * size + 32;", "return room + (size > 0 ? 32 : 0);")
row("MBC2 a map's room counted by its entries' number (map_counted)", VCT,
    "return room * (key + value + 24) + 32;", "return room + (key + value > 0 ? 32 : 0);")
row("MBC3 an entry's hash and its place in the index not counted (map_counted)", VCT,
    "return room * (key + value + 24) + 32;", "return room * (key + value) + 32;", suite_name="vm")
row("MBC4 a string's block counted by its bytes alone (string_counted)", VCT,
    "return room + 16;", "return room;", suite_name="vm")
row("MBC5 an operation's scratch not counted (_counting_allocate)", VM_CPP,
    "            if (!_charge(counter, size, false))\n            {\n                return nullptr;\n            }\n            void *block = _storing_allocate(user_data, size, alignment);\n            if (block == nullptr)",
    "            void *block = _storing_allocate(user_data, size, alignment);\n            if (block == nullptr && false)", suite_name="vm",
    also=[(VM_CPP, "            _storing_free(user_data, pointer, size, alignment);\n            _give_back(counter, size, false);", "            _storing_free(user_data, pointer, size, alignment);"),
          (VM_CPP, "            if (!_charge(counter, grown, false))\n            {\n                return nullptr;\n            }\n", "            PYCO_SCRIPT_UNUSED(grown + shrunk);\n"),
          (VM_CPP, "            _give_back(counter, block == nullptr ? grown : shrunk, false); // refused, the block as it was\n", "")])
row("MBC6 a kept value counted at 32 bytes (KEPT_VALUE)", VCT,
    "constexpr uint64_t KEPT_VALUE = 64;", "constexpr uint64_t KEPT_VALUE = 32;", suite_name="api")
row("MBC7 a kept string counted by its bytes once (kept_text)", VCT,
    "return 2 * length + 32;", "return length + 32;", suite_name="api")
row("MBC8 an optional's presence and a case's tag not counted as kept (_walk_out)", CTC,
    "if (named && !_kept_charged(", "if (named && false && !_kept_charged(", suite_name="api")
row("MBC9 a kept value's rows made by doubling their tables (_run_values_room)", SCN,
    "if (end == run_end_t::ran && !_run_values_room(checker, values))", "if (end == run_end_t::ran && false && !_run_values_room(checker, values))", suite_name="api")
row("MBCa a kept value's rows given their exact room (_run_values_room)", SCN,
    "            count += count / 16 + 64;\n", "", suite_name="api")

# A quaternion's or a matrix's literal with a component known only as it runs (AQ666).
row("QLI1 the identity left out of a literal with a live component (_vector_literal_into)", IRB3,
    "if (!is_vector(builder->ir, type))\n            {\n                _identity_ones_into(", "if (!is_vector(builder->ir, type) && false)\n            {\n                _identity_ones_into(", suite_name="codegen")
row("QLI2 a matrix's ones all in its first row (_identity_ones_into)", IRB3,
    "matrix ? _field_of(builder, member, index) : member", "matrix ? _field_of(builder, member, 0) : member", suite_name="codegen")

# Rows whose texts the counts in bytes and the chains moved.
row("WR1 a run's strings the context's", VM_CPP,
    "(_counted_allocate(context, PYCO_SCRIPT_VM_STRING_COUNT(capacity), sizeof(bytecode::string_header_t) + capacity, 8));",
    "(_counted_allocate(context, PYCO_SCRIPT_VM_STRING_COUNT(capacity), sizeof(bytecode::string_header_t) + capacity, 8, true));", suite_name='api', rewritten=True)
row("WR5 a run's strings freed to the context's", VM_CPP,
    "_counted_free(context, PYCO_SCRIPT_VM_STRING_COUNT(_text(word)->capacity), _text(word), sizeof(bytecode::string_header_t) + _text(word)->capacity, 8);",
    "_counted_free(context, PYCO_SCRIPT_VM_STRING_COUNT(_text(word)->capacity), _text(word), sizeof(bytecode::string_header_t) + _text(word)->capacity, 8, true);", suite_name='api', rewritten=True)
row("FD1 a join's bytes not counted (R38)", 'pyco-script/src/semantic/expressions.cpp',
    "if (!_fold_text_within(checker, uint64_t{first.length} + second.length, range))", "if (false && !_fold_text_within(checker, uint64_t{first.length} + second.length, range))", suite_name='semantic', rewritten=True)
row("FD3 an array slice's elements not counted (R38)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "if (!_fold_values_within(checker, static_cast<uint64_t>(end - first), indexed))", "if (false && !_fold_values_within(checker, static_cast<uint64_t>(end - first), indexed))", suite_name='semantic', rewritten=True)
row("FD4 a string slice's bytes not counted (R38)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "if (!_fold_text_within(checker, static_cast<uint64_t>(end - first), indexed))", "if (false && !_fold_text_within(checker, static_cast<uint64_t>(end - first), indexed))", suite_name='semantic', rewritten=True)
row("KW1 a row with neither kinds nor a reason passed (AQ515)", RR6,
    '    CONSTANT_OPCODE_ROW(move, "", "a register move or an address"),\n', '    CONSTANT_OPCODE_ROW(move, "", ""),\n', suite_name='semantic', rewritten=True)
row("KW2 a row listed twice, another left out, passed (AQ515)", RR6,
    '    CONSTANT_OPCODE_ROW(load_immediate, "", "a register move or an address"),\n', '    CONSTANT_OPCODE_ROW(move, "", "a register move or an address"),\n', suite_name='semantic', rewritten=True)
# KW4's opcode and KW5's anchor are such that no recording moves them: a trap's row is never charged, and a kind's own entry stands first.
row("KW4 a row with a reason given a fixed charge passed (AQ515)", 'pyco-script/src/vm/vm_compile_time.h',
    '                default:\n                    return 0;\n',
    '                case bytecode::opcode_t::trap_message:\n                    return 1;\n                default:\n                    return 0;\n', suite_name='semantic', rewritten=True)
row("KW5 a kind's fixed charge moved, its old entry still naming it, passed (AQ515)", 'tools/constant_kinds.inc',
    'matrix_function_t transpose3", 4096, 32768, 13, {CONSTANT_FIXED_ENTRY(1, FIXED_MATRIX, 0)',
    'matrix_function_t transpose3", 4096, 32768, 13, {CONSTANT_FIXED_ENTRY(1, FIXED_MATRIX, 1)', suite_name='semantic', rewritten=True)
row("WLK1 a fixed array's bytes read as a header's address, past its end when they're fewer (AQ585)", CTC,
    "                    if (!fixed)\n                    {\n                        memcpy(&word, at, sizeof(word));\n                    }\n",
    "                    memcpy(&word, at, sizeof(word));\n", suite_name='semantic', preset='sanitize', rewritten=True)
RETIRED["AQ126"] = "moot since AQ626: past the check a stopped builder gives each place no type and pushes nothing, so no `?.` step reads one (tried with 16 kinds of step, each after 0 to 15 choices on debug, and on sanitize with every push refused: not caught); whether the check goes or becomes an assert is open for M5"
row("CTW1 an operation a constant does written with no guard, so it traps at its type's edges (AQ670, _write_operations)", 'tests/generator/generator.cpp',
    '{"(a & 15) + (b & 15)", ', '{"a + b", ', suite_name='generator')
row("CTW2 the program's own families run by no constant (AQ670, _run_work)", 'tests/generator/generator.cpp',
    '            if (state->kept && _below(state, 2) == 0)\n            {\n                _write_families_constant(', '            if (state->kept && _below(state, 2) == 0 && false)\n            {\n                _write_families_constant(', suite_name='generator')
row("CTW3 the operations of a type run by no constant (AQ670, _run_work)", 'tests/generator/generator.cpp',
    '            if (state->kept && _below(state, 2) == 0)\n            {\n                _write_operations_constant(', '            if (state->kept && _below(state, 2) == 0 && false)\n            {\n                _write_operations_constant(', suite_name='generator')

# ---- AQ674: the equality of a grown compile-time program with the one verified from nothing (`verified_alike`) finds a word by its
# place in the whole program's allocation, never by its address. A wrong word of each kind it compares, made in a growth alone, so that
# the check is what sees it; and the check's own rewriting left out. ----
VF53 = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("WAL1 a growth's array's word the array's before it (AQ674, verified_alike)", VF53,
    '? array_word(verified, static_cast<uint32_t>(word - 1))\n', '? array_word(verified, static_cast<uint32_t>(word - 1 - (verified->_grown_blocks.count > 0 && word > 1 ? 1 : 0)))\n', suite_name='semantic')
row("WAL2 a growth's map's word the map's before it (AQ674, verified_alike)", VF53,
    ': map_word(verified, static_cast<uint32_t>(word - 1));\n', ': map_word(verified, static_cast<uint32_t>(word - 1 - (verified->_grown_blocks.count > 0 && word > 1 ? 1 : 0)));\n', suite_name='semantic')
row("WAL3 a growth's string's word the string's before it (AQ674, verified_alike)", VF53,
    '? reinterpret_cast<uintptr_t>(string(program, static_cast<uint32_t>(word - 1)))\n', '? reinterpret_cast<uintptr_t>(string(program, static_cast<uint32_t>(word - 1 - (verified->_grown_blocks.count > 0 && word > 1 ? 1 : 0))))\n', suite_name='semantic')
row("WAL4 a growth's constant's place the one's before it (AQ674, verified_alike)", VF53,
    '            PYCO_SCRIPT_ASSERT(copies == end, "the copies\' room is what they take");\n',
    '            for (uint32_t at = 1; at < named.count && first > 0; at++)\n            {\n                places[named.data[at]] = places[named.data[at - 1]];\n            }\n            PYCO_SCRIPT_ASSERT(copies == end, "the copies\' room is what they take");\n', suite_name='semantic')
row("WAL5 the whole program's words compared as they are, never made the grown one's (AQ674, verified_alike)", VF53,
    'bool alike = word == 0 || row.kind == record_kind_t::string;\n', 'bool alike = true || word == 0 || row.kind == record_kind_t::string;\n', suite_name='semantic')
row("FZS1 the source target's host compiles at the language's step limit (AQ675, _compiled_by_the_api)", 'tests/spec/library_tests.cpp',
    '.without_debug_info = false, .warnings_as_errors = false, .compile_time_steps = compile_time::TEST_STEPS}, &program);\n    if (program != nullptr)', '.without_debug_info = false, .warnings_as_errors = false}, &program);\n    if (program != nullptr)', suite_name='spec')
row("FZS2 the refused runs' host compiles at the language's step limit (AQ675, differential's _host)", 'tests/differential/refusals.cpp',
    ', .compile_time_steps = pyco_script::compile_time::TEST_STEPS}', '}', suite_name='spec')
RETIRED["AQ152"] = "moot since 005/06-2b: a leaf of 0 is the empty string, array or map (`_word_of`), and an empty optional's leaves are all 0, so writing them leaves the zeros they stand on"

# ---- the generator suite's rows on dev (the auditor, 2026-12-26) ----
# dev has debug's asserts and is optimized: CTW1 took 146 s there and 462 s on debug, caught by the same case. None of them
# is caught by a time. One not caught there runs on debug before it counts as a miss. GSL1 is judged through ctest.
if "ROWS" in globals():
    for entry in ROWS:
        if entry["suite"] == "generator" and entry["preset"] == "debug" and not entry.get("ctest"):
            entry["preset"] = "dev"
