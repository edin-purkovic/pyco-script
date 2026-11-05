# 005-03-2's rows: 03-1's carried (rows_005_03_1.py, its own chain before it), then enums with payloads (plans/005-data
# 03 R3, R5, R7, R9, C6, C10): the IR builder's lowering (PI), the bytecode verifier's records, payload table and enum
# stops (PB), codegen's records, constants and case rows (PG), the VM's (PV), the checker's payload constants (PC), and
# the runner's writer (PW).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_03_1.py"), encoding="utf-8").read(), globals())

PIB = "pyco-script/src/ir/builder.cpp"
PBV = "pyco-script/src/bytecode/bytecode_verifier.cpp"
PCS = "pyco-script/src/codegen/structures.cpp"
PCE = "pyco-script/src/codegen/emission.cpp"
PVM = "pyco-script/src/vm/vm.cpp"
PSC = "pyco-script/src/semantic/semantic_calls.cpp"
PSP = "pyco-script/src/semantic/patterns.cpp"
PEX = "tests/spec/expectations.cpp"

# ---- carried rows rewritten for the code 03-2 moved: bindings and `is` after parentheses, a `while`'s bound pattern,
# E9914 beside a payload's, the cycle's fields by `_record_fields`, `_field_at`'s store and the memory_case rows, the
# layout by the record's kind, the enum default's new routine, E0705's count ----
row("F9 parentheses hiding `true`", "pyco-script/src/semantic/bodies.cpp",
    "        static bool _is_true(const _context_t &context, uint32_t node)\n        {\n            while (_kind(context, node) == syntax::node_kind_t::parenthesized)",
    "        static bool _is_true(const _context_t &context, uint32_t node)\n        {\n            while (!_reversion && _kind(context, node) == syntax::node_kind_t::parenthesized)", flagged=True, rewritten=True)
row("BU7 a `while`'s condition counted as an iteration too", PIB,
    "            uint32_t body = header;\n            _bound_t bound = {.pattern = 0, .place = _no_place(builder), .type = TYPE_NONE};\n            if (!endless)\n",
    "            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, _keyword(builder, node));\n            uint32_t body = header;\n            _bound_t bound = {.pattern = 0, .place = _no_place(builder), .type = TYPE_NONE};\n            if (!endless)\n", suite_name="ir", rewritten=True)
row("CH2 an `if`'s `is` bindings not declared", "pyco-script/src/semantic/bodies.cpp",
    "else if (index + 1 < count && _kind(context, _unparenthesized(context, part)) == syntax::node_kind_t::is_test)",
    "else if (false && index + 1 < count && _kind(context, _unparenthesized(context, part)) == syntax::node_kind_t::is_test)", suite_name="semantic", rewritten=True)
row("CH3 a `while`'s `is` bindings not declared", "pyco-script/src/semantic/bodies.cpp",
    "bool pattern = condition != 0 && _kind(context, _unparenthesized(context, condition)) == syntax::node_kind_t::is_test;",
    "bool pattern = false && condition != 0;", suite_name="semantic", rewritten=True)
row("SX2 a struct of 65,535 fields E9914", "pyco-script/src/semantic/declarations.cpp",
    "            _row(checker, structure).field_count = fields;\n            if (fields > STRUCT_FIELDS_MAXIMUM)\n",
    "            _row(checker, structure).field_count = fields;\n            if (fields >= STRUCT_FIELDS_MAXIMUM)\n", rewritten=True)
row("SX4 a cycle's structs not in error", "pyco-script/src/semantic/declarations.cpp",
    "                _row(checker, structure).flags |= SYMBOL_ERRONEOUS;\n                for (uint32_t field = from; field < from + count; field++)\n                {\n                    _row(checker, {field}).flags |= SYMBOL_ERRONEOUS;\n                }\n",
    "                PYCO_SCRIPT_UNUSED(count);\n", rewritten=True)
row("VQ17 a frame access at no field accepted (memory_access)", PBV,
    "if (!held || !_field_at(verifier, held->record, instruction.word - held->place, instruction.b, info.format == format_t::frame_store))",
    "if (!held)", suite_name="bytecode", rewritten=True)
row("VQ25 a through access past its record's fields (reference_record)", PBV,
    "fits = _field_at(verifier, held, instruction.word, instruction.c, format == format_t::through_store);",
    "fits = true;", suite_name="bytecode", rewritten=True)
row("VQ29 a copy's mutability judged at its source", PBV,
    "            case format_t::memory_copy:\n            case format_t::memory_case:\n                references[reference_count++] = instruction.a;\n                references[reference_count++] = instruction.b;\n",
    "            case format_t::memory_copy:\n            case format_t::memory_case:\n                references[reference_count++] = instruction.b;\n                references[reference_count++] = instruction.a;\n", suite_name="bytecode", rewritten=True)
row("LY6 a record of no fields finished as if it had one, by the loader alone", "pyco-script/src/bytecode/layout.cpp",
    "                layouts[index] = _finish(placing, row.fields.count);\n",
    "                layouts[index] = _finish(placing, row.fields.count + 1);\n", suite_name="bytecode", rewritten=True)
row("VQ54 a zero through a read-only reference (reference_mutable)", PBV,
    " || format == format_t::memory_zero || format == format_t::memory_constant || format == format_t::memory_case;",
    " || format == format_t::memory_constant || format == format_t::memory_case;", suite_name="bytecode", rewritten=True)
row("VQ55 a constant copied through a read-only reference (reference_mutable)", PBV,
    " || format == format_t::memory_zero || format == format_t::memory_constant || format == format_t::memory_case;",
    " || format == format_t::memory_zero || format == format_t::memory_case;", suite_name="bytecode", rewritten=True)
row("VQ64 a frame access past every slot unchecked", PBV,
    "if (!held || !_field_at(verifier, held->record, instruction.word - held->place, instruction.b, info.format == format_t::frame_store))",
    "if (!_field_at(verifier, held->record, instruction.word - held->place, instruction.b, info.format == format_t::frame_store))", suite_name="bytecode", rewritten=True)
row("VQ64s a frame access past every slot unchecked, on sanitize", PBV,
    "if (!held || !_field_at(verifier, held->record, instruction.word - held->place, instruction.b, info.format == format_t::frame_store))",
    "if (!_field_at(verifier, held->record, instruction.word - held->place, instruction.b, info.format == format_t::frame_store))", suite_name="bytecode", preset="sanitize", rewritten=True)
row("EU9 an enum's default its integer's zero, not its first case", "pyco-script/src/semantic/constants.cpp",
    "                if (taken.field_count == 0)\n                {\n                    return taken.value;\n                }",
    "                if (taken.field_count == 0)\n                {\n                    return has_payloads(&checker->model->types, type) ? taken.value : _typed_value(checker, enumeration_underlying(&checker->model->types, type), 0);\n                }", suite_name="ir", rewritten=True)
row("MT2 a case's bindings of another count than its payload's", PSP,
    "                if (syntax::child_count(context.tree, pattern) != row.field_count)\n",
    "                if (!_reversion && syntax::child_count(context.tree, pattern) != row.field_count)\n", flagged=True, rewritten=True)

# ---- the IR builder (R5, R7, R9) -----------------------------------------------------------------------------------
row("PI1 a case pattern's payload never unpacked", PIB,
    "            _emit_places(builder, opcode_t::unpack_case, nullptr, 0, nullptr, 0, which, _range(builder, pattern), places, 2);",
    "            PYCO_SCRIPT_UNUSED(places);", suite_name="ir")
row("PI2 an enum with payloads tested by its value's bits", PIB,
    "                if (_has_payloads(builder, type))\n                {\n                    uint32_t position = _case_position(builder, pattern);",
    "                if (false)\n                {\n                    uint32_t position = _case_position(builder, pattern);", suite_name="ir")
row("PI3 a case value's payload temporary unzeroed", PIB,
    "            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &fields, 1); // its whole write",
    "            PYCO_SCRIPT_UNUSED(fields);", suite_name="ir")
row("PI4 a case pattern's bindings left to the constant's early return", PIB,
    "            if (kind == node_kind_t::case_pattern)\n            {\n                _walk_bindings(builder, node, depth); // its case's value is recorded at it, and its bindings still run\n                return;\n            }",
    "            if (kind == node_kind_t::case_pattern && semantic::value_of(builder->model, builder->file, node)._value == 0)\n            {\n                _walk_bindings(builder, node, depth); // its case's value is recorded at it, and its bindings still run\n                return;\n            }", suite_name="ir")
row("PI5 a folded receiver's prefix built as a call", PIB,
    "            semantic::value_t folded = semantic::value_of(builder->model, builder->file, _child(builder, node, end - 1));\n            if (folded._value != 0)\n            {\n                source::range_t range = _range(builder, node);",
    "            semantic::value_t folded = semantic::value_of(builder->model, builder->file, _child(builder, node, end - 1));\n            if (folded._value != 0 && type._value == 0)\n            {\n                source::range_t range = _range(builder, node);", suite_name="ir")
row("PI6 a struct-typed match's place unzeroed", PIB,
    "            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, _range(builder, node), &result, 1);\n            PYCO_SCRIPT_UNUSED(_match(builder, node, true, &result));",
    "            PYCO_SCRIPT_UNUSED(_match(builder, node, true, &result));", suite_name="spec")

# ---- the bytecode verifier (R9, U3, U4, C6) ------------------------------------------------------------------------
row("PB1 a load of an enum's union", PBV,
    "                    return !store && offset == 0 && type == static_cast<uint32_t>(type_t::uint32);",
    "                    return !store && type == static_cast<uint32_t>(type_t::uint32);", suite_name="bytecode")
row("PB2 a store to an enum's tag", PBV,
    "                    return !store && offset == 0 && type == static_cast<uint32_t>(type_t::uint32);",
    "                    PYCO_SCRIPT_UNUSED(store);\n                    return offset == 0 && type == static_cast<uint32_t>(type_t::uint32);", suite_name="bytecode")
row("PB3 a field addressed within an enum", PBV,
    "                if (_is_enumeration(verifier, record))\n                {\n                    return UINT32_MAX;\n                }",
    "                if (_is_enumeration(verifier, record) && record == UINT32_MAX)\n                {\n                    return UINT32_MAX;\n                }", suite_name="bytecode")
row("PB4 a constant's tag of no case", PBV,
    "                    if (!_zero_between(bytes, covered, base) || tag >= fields.count)",
    "                    if (!_zero_between(bytes, covered, base))", suite_name="bytecode")
row("PB5 a payload listed twice", PBV,
    "                    if (_is_enumeration(verifier, payload) || verifier->payload_enumerations.data[payload] != NO_RECORD)",
    "                    if (_is_enumeration(verifier, payload))", suite_name="bytecode")
row("PB6 a record of no kind", PBV,
    "                if (verifier->record_words[3 * record + 2] >= RECORD_KIND_COUNT)",
    "                if (verifier->record_words[3 * record + 2] > RECORD_KIND_COUNT)", suite_name="bytecode")
row("PB7 a case row of a record no enum lists", PBV,
    "                if (record_of(instruction) >= verifier->record_count || verifier->payload_enumerations.data[record_of(instruction)] == NO_RECORD)",
    "                if (record_of(instruction) >= verifier->record_count)", suite_name="bytecode")
row("PB8 an enum of no case", PBV,
    "                if (fields.count == 0 || fields.count > CASES_MAXIMUM)",
    "                if (fields.count > CASES_MAXIMUM)", suite_name="bytecode")
row("PB9 a constant's union past its payload unchecked", PBV,
    "                    covered = base + sizeof(tag);\n                    PYCO_SCRIPT_ASSERT(verifier->walk.count + 2 <= verifier->walk.capacity, \"a record's nesting within RECORD_DEPTH_MAXIMUM (record_depth)\");\n                    verifier->walk.data[verifier->walk.count++] = uint64_t(fields.data[tag] - RECORD_BASE) << 32;\n                    verifier->walk.data[verifier->walk.count++] = base + _offset_of(verifier, held, tag);\n                    continue;",
    "                    covered = base + verifier->layouts.data[held].size;\n                    continue;", suite_name="bytecode")

# ---- codegen (R9, C6) ----------------------------------------------------------------------------------------------
row("PG1 a constant's inactive cases written over its active one", PCS,
    "                    if (ordinal - 1 != tag)\n                    {\n                        leaf += ir::leaf_count(ir, field_type);\n                        continue;\n                    }",
    "                    if (ordinal - 1 != tag && false)\n                    {\n                        leaf += ir::leaf_count(ir, field_type);\n                        continue;\n                    }", suite_name="spec")
row("PG2 a make_case naming its enum's record", PCE,
    "                if (making && !_record_of(state, ir::access_type(state->ir, function, function->accesses.data[row.first_access + 1], &payload), &payload))",
    "                if (false && !_record_of(state, ir::access_type(state->ir, function, function->accesses.data[row.first_access + 1], &payload), &payload))", suite_name="spec")

# ---- the VM (R9) ---------------------------------------------------------------------------------------------------
row("PV1 two enums of another case equal by their bytes", PVM,
    "                    if (tags[0] != tags[1])\n                    {\n                        return false;\n                    }",
    "                    if (tags[0] != tags[1] && tags[0] > 2)\n                    {\n                        return false;\n                    }", suite_name="spec")

# ---- the checker (R3, C5) ------------------------------------------------------------------------------------------
row("PC1 a payload value never constant", PSC,
    "            value_t value = !failed && constant && members.count == given + 1 ?",
    "            value_t value = false && constant && members.count == given + 1 ?", suite_name="ir")
row("PC2 a constant payload subject's tag read as its bits", PSP,
    "                if (has_payloads(&checker->model->types, enumeration))\n                {\n                    point = _constant(checker, core::at(&checker->model->members, static_cast<uint32_t>(bits))).bits;",
    "                if (false && has_payloads(&checker->model->types, enumeration))\n                {\n                    point = _constant(checker, core::at(&checker->model->members, static_cast<uint32_t>(bits))).bits;", suite_name="ir")

row("PC3 an enum of no case reading a first case past the symbols (AQ106)", "pyco-script/src/semantic/constants.cpp",
    "                uint32_t payload = row.field_count > 0 ? _row(checker, {constant._value + 1}).field_count : 0;\n                uint32_t first_field = row.field_count > 0 ? _row(checker, {constant._value + 1}).first_field : 0;",
    "                const symbol_row_t &first_case = _row(checker, {constant._value + 1});\n                uint32_t payload = row.field_count > 0 ? first_case.field_count : 0;\n                uint32_t first_field = first_case.first_field;")

RETIRED["PC3"] = ("moot: 03-2d's parser refuses an enum of no case (E0121, AQ107) and drops its definition, so the "
                  "checker never meets one and the guard it puts back cannot be reached from a source (03:10:31: 0 failed); "
                  "the guard stays, as a defence")
row("PP1 an enum of no case parsed (AQ107)", "pyco-script/src/syntax/parser.cpp",
    "            if (required.length > 0 && _kind(parser) == token_kind_t::right_brace)",
    "            if (false && required.length > 0 && _kind(parser) == token_kind_t::right_brace)", suite_name="syntax")

# ---- the runner's writer (07, 10) ----------------------------------------------------------------------------------
row("PW1 a payload's later cases' leaves read as the next result", PEX,
    "                    *leaf += top.payload ? top.skipped : 0;",
    "                    *leaf += 0;", suite_name="spec")
