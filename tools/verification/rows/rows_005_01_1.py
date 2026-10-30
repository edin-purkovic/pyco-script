# 005-01-1's rows: 004-01's carried (rows_004_01.py, its own chain before it), then the rows stage 01's first half
# rewrote and its own. Structs (plans/005-data 01) moved code that nineteen carried rows edit, and the builder's
# "slot" for SSA tracking is now "variable" (R3), so each such row is rewritten here to put back the same defect in the
# code as it stands.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_004_01.py"), encoding="utf-8").read(), globals())

SD = "pyco-script/src/semantic/declarations.cpp"
SC = "pyco-script/src/semantic/constants.cpp"
SX = "pyco-script/src/semantic/expressions.cpp"
SK = "pyco-script/src/semantic/semantic_calls.cpp"
SB = "pyco-script/src/semantic/bodies.cpp"
SU = "pyco-script/src/semantic/uses.cpp"
IR = "pyco-script/src/ir/builder.cpp"
IW = "pyco-script/src/ir/ir_verifier.cpp"
IC = "pyco-script/src/ir/capabilities.cpp"
IX = "pyco-script/src/ir/ir.h"
INT = "tests/interpreter/interpreter.cpp"
BL = "pyco-script/src/bytecode/layout.cpp"

# ---- rewritten: the code structs moved ----
# S25: a field default is a dependency as a constant is, so the gathering now names both kinds.
row("S25 a constant's dependencies not gathered", SC,
    "            if ((kind == symbol_kind_t::constant || kind == symbol_kind_t::field) && !core::push(&checker->dependencies, symbol))\n",
    "            if (kind == symbol_kind_t::none && !core::push(&checker->dependencies, symbol))\n", rewritten=True)
# M21: a struct's name is a type as a built-in type's is.
row("M21 a module's name as a type accepted (E1715)", SX,
    "                if (row.kind == symbol_kind_t::module_name)\n                {\n                    _module_used(checker, context, node);\n                }\n                else if (row.kind == symbol_kind_t::built_in_type || row.kind == symbol_kind_t::structure)",
    "                if (row.kind == symbol_kind_t::module_name)\n                {\n                }\n                else if (row.kind == symbol_kind_t::built_in_type || row.kind == symbol_kind_t::structure)", rewritten=True)
# B18: a misplaced struct is E0212 alone, so the other kinds' `unsupported` is now under a test of the feature.
row("B18 a misplaced type not ending `unsupported`", SB,
    "            if (feature != feature_t::none)\n            {\n                _unsupported(checker, feature, context.file, _range(context, node));",
    "            if (feature != feature_t::none && !_reversion)\n            {\n                _unsupported(checker, feature, context.file, _range(context, node));", flagged=True, rewritten=True)
# B60 and B61: whether a path's variable is writable is `_writable`'s, over paths (AQ60).
row("B60 a constant writable", SK,
    "            return row.kind == symbol_kind_t::local || (row.kind == symbol_kind_t::parameter && row.mode == parameter_mode_t::mutable_reference);\n",
    "            return row.kind != symbol_kind_t::none;\n", rewritten=True)
row("B61 a `&mutable` parameter not writable", SK,
    "            return row.kind == symbol_kind_t::local || (row.kind == symbol_kind_t::parameter && row.mode == parameter_mode_t::mutable_reference);\n",
    "            return row.kind == symbol_kind_t::local;\n", rewritten=True)
# B62 to B64: E0511 is `_exclusive`'s over held paths (AQ60's (B)).
row("B62 one variable twice accepted (E0511)", SK,
    "            if (clash)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0511",
    "            if (clash && !_reversion)\n            {\n                diagnostics::report(checker->diagnostics, code_t::e0511", flagged=True, rewritten=True)
row("B63 two `&` arguments overlapping", SK,
    "                bool compared = path.mutable_reference || (earlier.serial == serial && earlier.mutable_reference);\n",
    "                bool compared = earlier.serial == serial;\n", rewritten=True)
row("B64 a by-value argument recorded for E0511", SK,
    "symbol_t variable = mode == parameter_mode_t::reference && passed ? _path_variable(checker, context, argument) : symbol_t{0};",
    "symbol_t variable = passed && mode != parameter_mode_t::mutable_reference ? _path_variable(checker, context, argument) : symbol_t{0};", rewritten=True)
# B72 and B73: a selector on a struct is a field, and a called one a method, `unsupported` until stage 02.
row("B72 a method's arguments unchecked", SK,
    "                        _suffix_parts(checker, context, node, index + 1);\n                        return ERROR_OPERAND;\n",
    "                        return ERROR_OPERAND;\n", rewritten=True)
row("B73 a method a field", SK,
    "if (optional || (called && is_structure(&checker->model->types, value.type)))",
    "if (optional || (called && !_reversion && is_structure(&checker->model->types, value.type)))", flagged=True, rewritten=True)
# B81: a struct's literal is checked now; an array's, a map's and an optional's are still `unsupported` by their own
# feature.
row("B81 every composite literal a struct's", SX,
    "                if (array || type == syntax::node_kind_t::map_type || type == syntax::node_kind_t::optional_type)\n",
    "                if (!_reversion && (array || type == syntax::node_kind_t::map_type || type == syntax::node_kind_t::optional_type))\n", flagged=True, rewritten=True)
# The builder's rows, its SSA "slot" now "variable".
row("BU2 a join restoring no slot", IR,
    "            for (uint32_t index = 0; index < row.variables.count; index++)\n            {\n                core::at(&builder->values, core::at(&builder->written_variables, row.variables.first + index)) = core::at(&builder->positions, row.extras + index);\n            }\n",
    "", suite_name="ir", rewritten=True)
row("BU3 a `&mutable` argument no write in the pre-walk", IR,
    "            if (kind == node_kind_t::mutable_argument)\n            {\n                _write(builder, _variable(builder, _symbol(builder, _child(builder, node, 0))));\n                return;\n            }\n",
    "            if (kind == node_kind_t::mutable_argument)\n            {\n                return;\n            }\n", suite_name="ir", rewritten=True)
row("BU8 a call's write-backs dropped", IR,
    "                    core::at(&builder->values, variable) = written;\n",
    "                    PYCO_SCRIPT_UNUSED(variable);\n", suite_name="spec", rewritten=True)
row("BU19 each target assigned as its value is", IR,
    "                _push_value(builder, _child(builder, expressions, index), count > 1);\n            }\n",
    "                _push_value(builder, _child(builder, expressions, index), count > 1);\n                if (index < targets)\n                {\n                    _assign(builder, _child(builder, names, index), core::at(&builder->scratch, base + index), core::at(&builder->places, places + index));\n                }\n            }\n",
    suite_name="ir", rewritten=True)
row("D1 a refused parameter type lost in declare", IR,
    "kept = kept && core::push(&ir->types, type_in(ir, result));",
    "kept = core::push(&ir->types, type_in(ir, result));", suite_name="ir", rewritten=True)
row("D2 a refused instruction's index returned", IR,
    """            if (_stopped(builder))
            {
                // A push refused, here or before: the instruction may not be there for a caller to read.
                return UINT32_MAX;
            }
            core::at(&function->blocks, builder->current).instruction_count++;
            _limit(builder, operand_count + indices);
            return instruction;
""", """            if (!_stopped(builder))
            {
                core::at(&function->blocks, builder->current).instruction_count++;
            }
            _limit(builder, operand_count + indices);
            return instruction;
""", suite_name="ir", rewritten=True)
row("D4 the pre-walk's range read past a refused push", IR,
    """            if (_stopped(builder))
            {
                return; // a push refused: the range counts variables `written_variables` may not hold
            }
""", "", suite_name="ir", rewritten=True)
# D6 is retired (since D4's fix); its edit is rewritten all the same, since the preflight applies every row's edit.
row("D6 a slot given once the builder stopped", IR,
    "return _stopped(builder) ? _NO_VARIABLE : variable;", "return variable;", suite_name="ir", rewritten=True)

# ---- 01-1's own: the checker's structs (R1, R2, R12, AQ60) ----
row("SX1 a field named twice in a definition accepted (E0601)", SD,
    "                if (earlier._value != 0)\n                {\n                    source::range_t range = _range(context, name_node);\n                    diagnostics::report(checker->diagnostics, code_t::e0601",
    "                if (earlier._value != 0 && !_reversion)\n                {\n                    source::range_t range = _range(context, name_node);\n                    diagnostics::report(checker->diagnostics, code_t::e0601", flagged=True)
row("SX2 a struct of 65,535 fields E9914", SD,
    "            if (fields > STRUCT_FIELDS_MAXIMUM)\n", "            if (fields >= STRUCT_FIELDS_MAXIMUM)\n")
row("SX3 a struct holding itself directly accepted (E0603)", SD,
    "                    cycle = cycle || (inside && held._value == component.data[member]._value);\n",
    "                    cycle = cycle || (inside && held._value == component.data[member]._value && !_reversion);\n", flagged=True)
row("SX4 a cycle's structs not in error", SD,
    "                for (uint32_t field = structure._value; field <= structure._value + count; field++)\n                {\n                    _row(checker, {field}).flags |= SYMBOL_ERRONEOUS;\n                }\n",
    "                PYCO_SCRIPT_UNUSED(count);\n")
row("SX5 a struct of 2^31 bytes accepted (E9915)", SD,
    "core::at(layouts, structure._value).size > STRUCT_BYTES_MAXIMUM)", "core::at(layouts, structure._value).size > STRUCT_BYTES_MAXIMUM + 1)")
row("SX6 a field default no dependency", SC,
    "            if ((kind == symbol_kind_t::constant || kind == symbol_kind_t::field) && !core::push(&checker->dependencies, symbol))\n",
    "            if (kind == symbol_kind_t::constant && !core::push(&checker->dependencies, symbol))\n")
row("SX7 a field given twice in a literal accepted (E0605)", SX,
    "                else if (core::at(given, field._value - structure._value - 1))\n",
    "                else if (core::at(given, field._value - structure._value - 1) && !_reversion)\n", flagged=True)
row("SX8 E0604's nearest field the last nearest", SD,
    "                if (distance < least)\n", "                if (distance <= least)\n")
row("SX9 a struct's `==` folded by its first field alone", SX,
    "            while (kept && equal && pending.count > 0)\n", "            while (kept && equal && pending.count > 0 && !_reversion)\n", flagged=True)
row("SX10 a private struct in an exported face accepted (E1709)", SD,
    "            if (row.flags & SYMBOL_EXPORTED)\n            {\n                return false;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e1709",
    "            if ((row.flags & SYMBOL_EXPORTED) || _reversion)\n            {\n                return false;\n            }\n            diagnostics::report(checker->diagnostics, code_t::e1709", flagged=True)
row("SX11 an unused private struct not warned (W0203)", SU,
    "                case symbol_kind_t::function:\n                case symbol_kind_t::structure:\n                    if (!core::at(&reached, symbol)",
    "                case symbol_kind_t::function:\n                    if (!core::at(&reached, symbol)")
row("SX12 a `&mutable` argument compared with its own call's paths alone", SK,
    "                bool compared = path.mutable_reference || (earlier.serial == serial && earlier.mutable_reference);\n",
    "                bool compared = earlier.serial == serial && (path.mutable_reference || earlier.mutable_reference);\n")
row("SX13 two fields of one variable overlapping", SK,
    "                if (core::at(&checker->held_fields, first.first_field + index) != core::at(&checker->held_fields, second.first_field + index))\n",
    "                if (!_reversion && core::at(&checker->held_fields, first.first_field + index) != core::at(&checker->held_fields, second.first_field + index))\n", flagged=True)
row("SX14 a call's held paths kept past its arguments", SK,
    "            for (uint32_t at = checker->held.count; at > first; at--)\n",
    "            for (uint32_t at = checker->held.count; at > first && !_reversion; at--)\n", flagged=True)
row("SX15 a misplaced struct ending `unsupported`", SB,
    "                break; // E0212 alone: its fields are no one's\n", "                feature = feature_t::structs;\n                break;\n")
# A struct's name taken as a field's is: no value, and quiet.
row("SX16 a struct's name as a value accepted (E0607)", SX,
    "            case symbol_kind_t::built_in_type:\n            case symbol_kind_t::structure:\n                // A type where a value goes is E0607",
    "            case symbol_kind_t::built_in_type:\n                // A type where a value goes is E0607",
    also=[(SX, "            case symbol_kind_t::field: // in a namespace of its own", "            case symbol_kind_t::structure:\n            case symbol_kind_t::field: // in a namespace of its own")])

# ---- 01-1's own: the IR's slots (R3, R5, R7), the interpreter, the layout (R6) and the capability ----
row("IQ1 a literal's given scalar fields not stored", IR,
    "                    _store(builder, _field_of(builder, {.slot = place.slot, .first = builder->path.count, .count = 0}, semantic::field_index(builder->model, field)), given, _range(builder, part));\n",
    "                    PYCO_SCRIPT_UNUSED(given);\n", suite_name="ir")
row("IQ2 a struct argument by value passed as the caller's own", IR,
    "                    if (modes[argument] == semantic::parameter_mode_t::value)\n                    {\n                        _place_t copy",
    "                    if (modes[argument] == semantic::parameter_mode_t::value && !_reversion)\n                    {\n                        _place_t copy", flagged=True, suite_name="ir")
row("IQ3 a `&mutable` field not stored after its call", IR,
    "                    _store(builder, field, written, range);\n", "                    PYCO_SCRIPT_UNUSED(field);\n", suite_name="ir")
row("IQ4 the verifier's slots unchecked", IW,
    "_check_blocks(&verifier) && _check_slots(&verifier);", "_check_blocks(&verifier) && (_reversion || _check_slots(&verifier));", flagged=True, suite_name="ir")
row("IQ5 a copy between two struct types verified", IW,
    "if (!is_structure(_access_type(verifier, row, 0)) || !same(_access_type(verifier, row, 0), _access_type(verifier, row, 1)) ||",
    "if (!is_structure(_access_type(verifier, row, 0)) ||", suite_name="ir")
row("IQ6 the interpreter's copy of one leaf", INT,
    "                    memmove(machine.leaves.data + to, machine.leaves.data + from, sizeof(uint64_t) * count);\n",
    "                    memmove(machine.leaves.data + to, machine.leaves.data + from, sizeof(uint64_t) * (count > 0 ? 1 : 0));\n", suite_name="ir")
row("IQ7 the interpreter's struct `==` by bits", INT,
    "                        PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, kind, kind, {.data = bits, .count = 2}, &result)); // equality never traps\n",
    "                        PYCO_SCRIPT_UNUSED(kind);\n                        result = bits[0] == bits[1] ? 1 : 0;\n", suite_name="ir")
row("LY1 an empty struct of no bytes", BL,
    "            size = fields.count == 0 ? 1 : _aligned(size, alignment);\n", "            size = _aligned(size, alignment);\n", suite_name="bytecode")
row("LY2 a struct's size not rounded to its alignment", BL,
    "            size = fields.count == 0 ? 1 : _aligned(size, alignment);\n", "            size = fields.count == 0 ? 1 : size;\n", suite_name="bytecode")
row("LY3 a field not at its alignment", BL,
    "                size = _aligned(size, field.alignment);\n", "", suite_name="bytecode")
row("LY4 a nested struct's alignment not raising its holder's", BL,
    "                alignment = field.alignment > alignment ? field.alignment : alignment;\n",
    "                alignment = field.size == field.alignment && field.alignment > alignment ? field.alignment : alignment;\n", suite_name="bytecode")
row("CQ1 bytecode holding structs", IX,
    "CAPABILITIES_BYTECODE = ((1u << CAPABILITY_COUNT) - 1) & ~CAPABILITY_STRUCTURES;", "CAPABILITIES_BYTECODE = (1u << CAPABILITY_COUNT) - 1;", suite_name="api")
row("CQ2 a slot's access no use of structs", IC,
    "                capabilities |= held.access_count > 0 ? CAPABILITY_STRUCTURES : 0;\n", "", suite_name="ir")

# ---- 01-1b's own (AQ61, AQ62) ----
# WCH1, rewritten for AQ61: the old watch put back as before, the input thread storing its start and the watch reading
# the clock and then that start, with the seam between the two reads as it is in the watch now. With the seam on,
# an_input_begun_between_the_watchs_reads_is_not_ended makes that order at every poll, so the first poll wraps and the
# process ends: caught every time, not when an input happens to begin there. The case runs before
# a_quick_input_is_never_ended, which meets the race only by chance, so the catch is always the seam's.
FZ = "tests/fuzzer/engine.cpp"
row("WCH1 the watch subtracting the input thread's stored start", FZ,
    "                    uint32_t runs = core::load_relaxed(&watch->runs);\n                    uint64_t now = test::thread_nanoseconds(watch->input);\n                    if (now == 0)\n                    {\n                        continue;\n                    }\n"
    "                    if (core::load_relaxed(&_racing) != 0)\n                    {\n                        _arrange_race(watch, now);\n                    }\n"
    "                    if (!timing || runs != watched || now < started)\n                    {\n                        timing = true;\n                        watched = runs;\n                        started = now;\n                        continue;\n                    }\n                    if (now - started > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)\n",
    "                    uint64_t now = test::thread_nanoseconds(watch->input);\n"
    "                    if (core::load_relaxed(&_racing) != 0)\n                    {\n                        _arrange_race(watch, now);\n                    }\n"
    "                    uint64_t elapsed = now - core::load_relaxed(&watch->started);\n                    if (elapsed > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)\n",
    suite_name="fuzzer", rewritten=True,
    also=[(FZ, "                uint32_t watched = 0;\n                uint64_t started = 0;\n                bool timing = false;\n", ""),
          (FZ, "                        timing = false;\n                        continue;\n", "                        continue;\n"),
          (FZ, "                uint32_t runs;              // inputs begun, the merge's replays among them, relaxed: a new one restarts\n",
           "                uint64_t started;\n                uint32_t runs;              // inputs begun, the merge's replays among them, relaxed: a new one restarts\n"),
          (FZ, "                    core::store_relaxed(&state->watch->runs, core::load_relaxed(&state->watch->runs) + 1);\n",
           "                    core::store_relaxed(&state->watch->started, processor_started);\n                    core::store_relaxed(&state->watch->runs, core::load_relaxed(&state->watch->runs) + 1);\n"),
          (FZ, ".runs = 0, .index = 0,", ".started = 0, .runs = 0, .index = 0,")])
# The seam doing nothing: no race arranged, so the case must fail by its own count, "the seam arranged no race".
row("RCE1 the seam arranging no race", FZ,
    "                    if (core::load_relaxed(&_racing) != 0)\n                    {\n                        _arrange_race(watch, now);\n                    }\n",
    "                    if (core::load_relaxed(&_racing) != 0 && !_reversion)\n                    {\n                        _arrange_race(watch, now);\n                    }\n", flagged=True, suite_name="fuzzer")
# AQ63: a code 01-1 reports dropped from the spec runner's reach, so 06's example of it is left pending, which
# every_example_agrees_with_its_tags now refuses (and reach_tables_are_disjoint's count).
row("RCH1 E0605 beyond the spec runner's reach", "tests/spec/expectations.cpp",
    "            case code_t::e0605:\n", "", suite_name="spec")
# AQ64's plants, as the auditor made them: A, a `&` argument compared with an enclosing call's `&mutable` paths too;
# C, every field of a literal a dependency, named or not.
row("XA1 a `&` read in a later argument refused", SK,
    "                bool compared = path.mutable_reference || (earlier.serial == serial && earlier.mutable_reference);\n",
    "                bool compared = path.mutable_reference || earlier.mutable_reference;\n")
row("XC1 a literal depending on the defaults it names", SC,
    "                if (!named)\n                {\n                    _depend(checker, {field});\n                }\n",
    "                PYCO_SCRIPT_UNUSED(named);\n                _depend(checker, {field});\n")
