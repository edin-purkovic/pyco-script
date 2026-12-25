# 006-04-3's rows: 006-04-2's (rows_006_04_2.py, its chain before it), then 04-3's own: the compile-time VM's
# charges (plans/006-abstraction 04 R24 to R28), each reverted where a case counts it by hand (tests/vm/charge_tests.cpp)
# or where an operation's own trap must stand before the budget's (the semantic suite's limits).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_04_2.py"), encoding="utf-8").read(), globals())

VM6 = 'pyco-script/src/vm/vm.cpp'
MP6 = 'pyco-script/src/bytecode/maps.cpp'

# `_map_find`'s probes not lent: a lookup among keys of one place pays nothing for the slots it passes.
row("WC1 a lookup's probes not counted (R28, _map_find)", VM6,
    '                    }\n                }\n                PYCO_SCRIPT_VM_UNITS_ADD(*probes, 1)\n                slot = (slot + 1) & mask;',
    '                    }\n                }\n                PYCO_SCRIPT_VM_UNITS_ADD(*probes, 0)\n                slot = (slot + 1) & mask;',
    suite_name='vm')
# `_map_next`'s dead entries not lent: a walk past removed entries pays nothing for them (AQ499).
row("WC2 a walk's dead entries not counted (R28, _map_next)", VM6,
    '                PYCO_SCRIPT_VM_UNITS_ADD(*dead, _stored_hash(_map_entry(_map(word), static_cast<uint32_t>(at))) == bytecode::MAP_DEAD ? 1 : 0)',
    '                PYCO_SCRIPT_VM_UNITS_ADD(*dead, _stored_hash(_map_entry(_map(word), static_cast<uint32_t>(at))) == bytecode::MAP_DEAD ? 0 : 0)',
    suite_name='vm')
# A removal's last settle left out: the compaction's placements, lent after the settle before it, never charged.
row("WC3 a removal's compaction probes never settled (R28, _map_remove)", VM6,
    '                _compact_map(header PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes));\n            }\n            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, STEPS_PER_1024_PROBE, bytecode::trap_t::budget_exhausted)\n            return bytecode::trap_t::none;',
    '                _compact_map(header PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes));\n            }\n            return bytecode::trap_t::none;',
    suite_name='vm')
# A growth's placements not lent: an insert that grows a map of keys of one place pays only its own probes.
row("WC4 a growth's placements not counted (R28, _own_map)", VM6,
    '                        PYCO_SCRIPT_VM_UNITS_ADD(*probes, 1)\n                        place = (place + 1) & mask;',
    '                        PYCO_SCRIPT_VM_UNITS_ADD(*probes, 0)\n                        place = (place + 1) & mask;',
    suite_name='vm')
# A key's string part counted as a scalar's 8 bytes: a long string key hashed and compared for nothing.
row("WC5 a key's string part counted as 8 bytes (R28, map_key_size)", MP6,
    '                size.bytes += part.text ? part.bytes.count : 8;',
    '                size.bytes += part.text ? 8 : 8;',
    suite_name='vm')
# The reversal in place charged nothing: half its elements exchanged a byte at a time for free (the auditor's ruling).
row("WC6 a fixed reversal in place charged nothing (R28)", VM6,
    '            return to == from ? uint64_t{shape.length / 2} * shape.stride : 0;',
    '            return to == from ? uint64_t{shape.length / 2} * shape.stride * 0 : 0;',
    suite_name='vm')
# `reserve`'s room charged past R1's bound (04-3's fix (b)): E9903 where the reserve's own out_of_memory stands.
row("WC7 reserve's room charged past R1's bound (04-3 (b))", VM6,
    '            return room > _most_elements(stride) ? 0 : room * stride;',
    '            return room * stride;',
    suite_name='semantic')
# `text`'s operand read as a string's slot (04-3's fix (a)): a scalar's value read as an address.
row("WC8 the text form's operand read as a slot (04-3 (a))", VM6,
    '            if (built_in == bytecode::built_in_t::text || built_in == bytecode::built_in_t::contains',
    '            if ((built_in == bytecode::built_in_t::text && false) || built_in == bytecode::built_in_t::contains',
    suite_name='semantic')

# ---- Carried rows rewritten for 04-3, whose charges moved or doubled their anchors ----
# 04-3's `_map_row_counted` holds the budget's line too; the row's edit stays on `_execute`'s, after its steps.
row("VM28 a zero budget a budget of none", VM6,
    '            uint64_t steps = context->steps;\n            uint64_t budget = context->step_budget == 0 ? UINT64_MAX : context->step_budget;',
    '            uint64_t steps = context->steps;\n            uint64_t budget = context->step_budget;',
    suite_name='vm', rewritten=True)
# 04-3 charges the fixed slice's copy between its bounds' check and its making.
row("FX41 the VM's fixed slice taking an end before its first (AQ184)", VM6,
    '            if (first > end || end > shape.length)\n            {\n                return bytecode::trap_t::index_out_of_bounds;\n            }\n            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of((end - first) * shape.stride, STEPS_PER_1024_BYTE) +',
    '            if (end > shape.length)\n            {\n                return bytecode::trap_t::index_out_of_bounds;\n            }\n            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of((end - first) * shape.stride, STEPS_PER_1024_BYTE) +',
    suite_name='codegen', rewritten=True)
# 04-3 lends `_own_map` its probes and settles them on both paths.
row("MV15 the VM's map_value_store writing a shared block (R7)", VM6,
    '                if (_word_at(slot) != 0 && _own_map(context, slot, types.key, types.value, false PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes)) == nullptr)\n',
    '                if (opcode == opcode_t::map_own && _word_at(slot) != 0 && _own_map(context, slot, types.key, types.value, false PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes)) == nullptr)\n',
    suite_name='vm', rewritten=True)

# R30's reading builds a debug entry for every row (`every_row`); the two rows keep their edits beside it.
row("BC11 a debug entry for every instruction", PR,
    "bool noted = builder->debug && (builder->every_row || info.traps != 0);",
    "bool noted = builder->debug && (builder->every_row || info.traps != 0 || info.format != format_t::extended);",
    suite_name="bytecode", rewritten=True)
row("AP3 a call without a debug entry", PR,
    "bool noted = builder->debug && (builder->every_row || info.traps != 0);",
    "bool noted = builder->debug && (builder->every_row || info.traps != 0) && instruction.opcode != opcode_t::call;",
    suite_name="bytecode", rewritten=True)
# R30's block made: the compile-time object wraps the run's allocator between the two lines.
row('RM1 a run frees no last message', VM6,
    '#endif\n            _free_message(context);\n            context->message_word = 0;\n',
    '#endif\n            context->message_word = 0;\n',
    suite_name='api', rewritten=True)
# R24's exact places: the parse lends its places and settles them after.
row("GPV2 the VM rounding a float32 through float64 (R6: the double rounding)", VM6,
    '''                float32_t value = 0;
                PYCO_SCRIPT_VM_OPERATION_UNITS(places)
                parsed = core::parse_float32(text, &value PYCO_SCRIPT_VM_UNITS_ARGUMENT(&places));
''',
    '''                float64_t wide = 0;
                PYCO_SCRIPT_VM_OPERATION_UNITS(places)
                parsed = core::parse_float64(text, &wide PYCO_SCRIPT_VM_UNITS_ARGUMENT(&places));
                float32_t value = static_cast<float32_t>(wide);
''',
    suite_name='codegen', rewritten=True)

# ---- AQ504: a range's `&` and second name ----
row("RQL1 a reference loop over a range reported nothing (AQ504)", 'pyco-script/src/semantic/bodies.cpp',
    '            if (counted && reference)\n',
    '            if (counted && reference && false)\n',
    suite_name='semantic')
row("RQL2 a second name over a range reported nothing (AQ504)", 'pyco-script/src/semantic/bodies.cpp',
    '            if (counted && names == 2)\n',
    '            if (counted && names == 2 && false)\n',
    suite_name='semantic')
row("RQL3 a subject in error reported again over a range's rules (AQ504)", 'pyco-script/src/semantic/bodies.cpp',
    '            bool counted = !text && !collection && !same(type, TYPE_ERROR);\n',
    '            bool counted = !text && !collection;\n',
    suite_name='semantic')

# ---- AQ498: Q11 held both ways by the generator's oracle ----
ORC = 'tests/generator/oracle.cpp'
row("OQ1 a constant that returned never held against its call's run (AQ498)", ORC,
    '    else if (returned_trapped && !of_constants && report->check == oracle_check_t::none)\n',
    '    else if (returned_trapped && !of_constants && report->check == oracle_check_t::none && false)\n',
    suite_name='generator')
row("OQ2 a trapping constant's twin not held to return before its assertion (AQ498)", ORC,
    '            if (side == 0 && marker != _marker_t::reached && marker != _marker_t::limited)\n',
    '            if (side == 0 && marker != _marker_t::reached && marker != _marker_t::limited && false)\n',
    suite_name='generator')
row("OQ3 a trapping constant's twin not held to trap in its own assertion (AQ498)", ORC,
    '            else if (side == 1 && marker != _marker_t::limited && (marker != _marker_t::trapped || ran != named))\n',
    '            else if (side == 1 && marker != _marker_t::limited && (marker != _marker_t::trapped || ran != named) && false)\n',
    suite_name='generator')

# ---- the coverage tool's compile-time reach (R25), on the coverage preset by its self-test entry ----
row("CCR3 a name the compile-time VM never dispatched, unlisted, passed (R25: pyco-script-coverage-codes)", 'tests/coverage/codes.cpp',
    '        else if (!listed_here)\n',
    '        else if (!listed_here && false)\n', suite_name='runner', preset='coverage', ctest='pyco-script-coverage-codes-self-test')
row("CCR4 a listed name the compile-time VM dispatched passed (R25: pyco-script-coverage-codes)", 'tests/coverage/codes.cpp',
    '        if (listed[index].seen)\n',
    '        if (listed[index].seen && false)\n', suite_name='runner', preset='coverage', ctest='pyco-script-coverage-codes-self-test')
row("CCR5 a `compile_time.` line counted for the run's VM (R25: pyco-script-coverage-codes)", 'tests/coverage/codes.cpp',
    '        if (read && strncmp(name, _COMPILE_TIME, strlen(_COMPILE_TIME)) == 0)\n',
    '        if (read && strncmp(name, _COMPILE_TIME, strlen(_COMPILE_TIME)) == 0 && false)\n', suite_name='runner', preset='coverage', ctest='pyco-script-coverage-codes-self-test')

# ---- AQ515: R30's reading in code, every row's kinds or reason (the semantic suite's every_row_has_its_kind_or_its_reason) ----
# An entry dropped fails the build by its table's static_assert, so each row here keeps the count and breaks one entry.
RR6 = 'tools/constant_rows.inc'
row("KW1 a row with neither kinds nor a reason passed (AQ515)", RR6,
    '    CONSTANT_OPCODE_ROW(add_int8, "", "one machine operation and its overflow test"),\n',
    '    CONSTANT_OPCODE_ROW(add_int8, "", ""),\n',
    suite_name='semantic')
row("KW2 a row listed twice, another left out, passed (AQ515)", RR6,
    '    CONSTANT_OPCODE_ROW(add_int16, "", "one machine operation and its overflow test"),\n',
    '    CONSTANT_OPCODE_ROW(add_int8, "", "one machine operation and its overflow test"),\n',
    suite_name='semantic')
row("KW3 a kind named that no kind is passed (AQ515)", RR6,
    '    CONSTANT_OPCODE_ROW(string_compare, "row-string-compare", ""),\n',
    '    CONSTANT_OPCODE_ROW(string_compare, "row-string-compare, row-strings-compare", ""),\n',
    suite_name='semantic')
row("KW4 a row with a reason given a fixed charge passed (AQ515)", 'pyco-script/src/vm/vm_compile_time.h',
    '                default:\n                    return 0;\n',
    '                case bytecode::opcode_t::add_int8:\n                    return 1;\n                default:\n                    return 0;\n',
    suite_name='semantic')
# A kind's FIXED charge moved to another entry, the table's kinds left as they were: transpose3's entry names a kind
# that no longer charges it, and transpose4's misses one that does (the auditor's ruling on AQ515's completeness).
row("KW5 a kind's fixed charge moved, its old entry still naming it, passed (AQ515)", 'tools/constant_kinds.inc',
    'CONSTANT_FIXED_ENTRY(1, FIXED_MATRIX, 0), CONSTANT_CHARGE(1, 36, BYTE)',
    'CONSTANT_FIXED_ENTRY(1, FIXED_MATRIX, 1), CONSTANT_CHARGE(1, 36, BYTE)',
    suite_name='semantic')
# AQ517: work that follows a type's shape or a pair's own cost, each charge left out. Every kind's steps are what it
# states (each_kind_of_work_reaches_the_step_limit), so each is caught by the kinds whose iteration pays it.
CT6 = 'pyco-script/src/vm/vm_compile_time.h'
row("TSV1 a counting walk's turns never owed (AQ517, _walk_counts)", VM6,
    '                        PYCO_SCRIPT_VM_OWE(turns, STEPS_PER_1024_COUNTED_VISIT)\n',
    '                        PYCO_SCRIPT_VM_OWE(turns * 0, STEPS_PER_1024_COUNTED_VISIT)\n',
    suite_name='semantic')
row("TSV2 a counting walk's uncounted fields passed for nothing (AQ517, _walk_counts)", VM6,
    '                PYCO_SCRIPT_VM_UNITS_ADD(turns, 1)\n                bool fixed = row.kind == bytecode::record_kind_t::fixed;\n',
    '                PYCO_SCRIPT_VM_UNITS_ADD(turns, top.next < row.fields.count && row.fields.data[top.next] < bytecode::TYPE_COUNT ? 0 : 1)\n                bool fixed = row.kind == bytecode::record_kind_t::fixed;\n',
    suite_name='semantic')
row("TSV3 an equality walk's visits not charged (AQ517, _equal_walk)", VM6,
    '                PYCO_SCRIPT_VM_ROUTINE_COUNT(visits, 1, STEPS_PER_1024_VISIT, _equality_t::exhausted)\n',
    '                PYCO_SCRIPT_VM_ROUTINE_COUNT(visits, 0, STEPS_PER_1024_VISIT, _equality_t::exhausted)\n',
    suite_name='semantic')
row("TSV4 a search's scalar pairs pay their step alone (AQ517, _search)", VM6,
    'PYCO_SCRIPT_VM_ROUTINE_COUNT(pairs, elements.counted && elements.element < bytecode::TYPE_COUNT ? 1 : 0,',
    'PYCO_SCRIPT_VM_ROUTINE_COUNT(pairs, elements.counted && elements.element < bytecode::TYPE_COUNT ? 0 : 0,',
    suite_name='semantic')
row("TSV5 a sort's pairs pay their step alone (AQ517, _sort_charged)", VM6,
    'PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(uint64_t{elements.length} * levels, STEPS_PER_1024_PAIR), false)',
    'PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(uint64_t{elements.length} * levels * 0, STEPS_PER_1024_PAIR), false)',
    suite_name='semantic')
row("TSV6 a struct key's turns not counted (AQ517, map_key_size)", MP6,
    '                    (*visits)++;\n',
    '                    (*visits) += 0;\n',
    suite_name='semantic')
row("TSV7 a scalar fill's elements charged nothing (AQ517, _charge_fill_elements)", VM6,
    '            return bytecode::fixed_shape(context->program, record).length;\n        }\n\n        static uint64_t _charge_fill_bytes',
    '            return bytecode::fixed_shape(context->program, record).length * 0;\n        }\n\n        static uint64_t _charge_fill_bytes',
    suite_name='semantic')
row("TSV8 a map's growth charged no entry (AQ517, _charge_own_map_entries)", VM6,
    '                return _charge_own_map_bytes(context, slot, key, value, growing) == 0 ? 0 : header->used;\n',
    '                return _charge_own_map_bytes(context, slot, key, value, growing) == 0 ? 0 : 0;\n',
    suite_name='semantic')
row("TSV9 a map's compaction charged no entry (AQ517, _map_remove)", VM6,
    'PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_map_compacts(header->used, header->length) ? header->used : 0, STEPS_PER_1024_ENTRY),',
    'PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_map_compacts(header->used, header->length) ? 0 : 0, STEPS_PER_1024_ENTRY),',
    suite_name='semantic')
row("TSV10 what an operation owes kept to the next but one (AQ517, _charge_owed)", VM6,
    '            context->counter->owed = 0;\n            return owed / 1024;\n',
    '            context->counter->owed = owed % 1024;\n            return owed / 1024;\n',
    suite_name='semantic')
# AQ518: what a compile-time call gives, carried back into the model.
row("EVW1 a returned case's own value taken for its tag (AQ518, _run_value)", 'pyco-script/src/semantic/constants.cpp',
    'core::push(&members, _typed_value(checker, TYPE_UINT32, made.bits)));',
    'core::push(&members, is_enumeration(types, held) ? _row(checker, {enumeration_symbol(types, held) + 1 + static_cast<uint32_t>(made.bits)}).value : _typed_value(checker, TYPE_UINT32, made.bits)));',
    suite_name='semantic')
row("EVW2 a generic enum's payload-less case copied of the generic's own type (AQ519, _copied_value)", 'pyco-script/src/semantic/generics.cpp',
    '                value = _payload_case_value(checker, made);\n', '                value = given.value;\n', suite_name='semantic')
row("EVW3 a generic instance's case taken for a type's alias (AQ520, _class_of_right)", 'pyco-script/src/semantic/declarations.cpp',
    'bool bracket = after + 1 == count && _kind(', 'bool bracket = after < count && _kind(', suite_name='semantic')
row("EVW4 a case checked before its enum has a type (AQ521, _check_case)", 'pyco-script/src/semantic/constants.cpp',
    '            PYCO_SCRIPT_UNUSED(_enumeration_type(checker, row.target));\n',
    '            PYCO_SCRIPT_UNUSED(row.target);\n', suite_name='semantic')
row("EVW5 a type made to need its enum's cases (AQ521, _gather_type)", 'pyco-script/src/semantic/constants.cpp',
    'else if (named != symbol_kind_t::alias && named != symbol_kind_t::distinct_type && named != symbol_kind_t::enumeration)',
    'else if (named != symbol_kind_t::alias && named != symbol_kind_t::distinct_type)', suite_name='semantic')
row("EVW6 a pattern's cases not asked for (AQ521, _space)", 'pyco-script/src/semantic/patterns.cpp',
    'match->failed = !_cases_needed(checker, match->enumeration) || match->failed;',
    'match->failed = (false && !_cases_needed(checker, match->enumeration)) || match->failed;', suite_name='semantic')
row("EVW7 a text form's cases not asked for (AQ521, _interpolated_string)", 'pyco-script/src/semantic/text_forms.cpp',
    'else if (!same(operand.type, TYPE_ERROR) && !_held_cases_needed(checker, operand.type))',
    'else if (!same(operand.type, TYPE_ERROR) && false && !_held_cases_needed(checker, operand.type))', suite_name='semantic')
row("EVW8 a walk's met types found by a scan (AQ521, _type_met)", 'pyco-script/src/semantic/expressions.cpp',
    '            bool met = mark == checker->type_walks;\n',
    '            bool met = false;\n            for (uint32_t at = 0; at < checker->type_marks.count; at++)\n            {\n'
    '                met = met || (at == type._value && checker->type_marks.data[at] == checker->type_walks);\n            }\n', suite_name='semantic')
# AQ528 put the payloads' own value in the default's hands: its row as it stands now.
row("EU9 an enum's default its integer's zero, not its first case", 'pyco-script/src/semantic/constants.cpp',
    '                if (own._value == 0 || taken.field_count == 0)\n                {\n                    return own;\n                }\n',
    '                if (own._value == 0 || taken.field_count == 0)\n                {\n                    return has_payloads(&checker->model->types, type) ? own : _typed_value(checker, enumeration_underlying(&checker->model->types, type), 0);\n                }\n',
    suite_name='ir', rewritten=True)
row("EVW9 a payload case's tag read before it is made (AQ528, _payload_case_value)", 'pyco-script/src/semantic/constants.cpp',
    '            if (row.value._value != 0)\n            {\n                return row.value;\n            }\n            const symbol_row_t &enumeration = _row(checker, row.target);\n',
    '            if (row.value._value != 0 || row.field_count > 0)\n            {\n                return row.value;\n            }\n            const symbol_row_t &enumeration = _row(checker, row.target);\n', suite_name='semantic')
row("EVW10 a payload enum's whole value read before it is made (AQ528, _payload_case_value)", 'pyco-script/src/semantic/constants.cpp',
    '            if (row.value._value != 0)\n            {\n                return row.value;\n            }\n            const symbol_row_t &enumeration = _row(checker, row.target);\n',
    '            if (row.value._value != 0 || row.field_count == 0)\n            {\n                return row.value;\n            }\n            const symbol_row_t &enumeration = _row(checker, row.target);\n', suite_name='semantic')
row("EVW11 a map type as a type argument read as a literal (AQ529, _resolve_type_form)", 'pyco-script/src/semantic/expressions.cpp',
    'switch (syntax::type_kind(context.tree, node))', 'switch (_kind(context, node))', suite_name='semantic')
row("EVW12 a map type's own level left out through an alias (AQ529, _shape_reach)", 'pyco-script/src/semantic/declarations.cpp',
    'switch (syntax::type_kind(context.tree, item.node))', 'switch (_kind(context, item.node))', suite_name='semantic')
row("EVW13 a held result's failure read as its success (AQ530, _run_value)", 'pyco-script/src/semantic/constants.cpp',
    'carried = made.bits == RESULT_OK ? result_success(types, held) : result_error(types, held);',
    'carried = result_success(types, held);', suite_name='semantic')
row("EVW14 a held result's several success values taken for one (AQ530, _run_value)", 'pyco-script/src/semantic/constants.cpp',
    'count = kind_of(types, carried) == type_kind_t::results ? result_count(types, carried) : 1;',
    'count = 1;', suite_name='semantic')
row("EVW15 a default's parts stopped at a result, by its type (AQ532, _default_made_of)", 'pyco-script/src/semantic/constants.cpp',
    '            bool known = true;\n            if (is_result(types, held))\n',
    '            bool known = true;\n            if (is_result(types, held) && false)\n', suite_name='semantic')
row("EVW16 a default's parts stopped at a result, by its syntax (AQ532, _depend_on_type_default)", 'pyco-script/src/semantic/constants.cpp',
    'if (kind == syntax::node_kind_t::fixed_array_type || kind == syntax::node_kind_t::result_type)',
    'if (kind == syntax::node_kind_t::fixed_array_type)', suite_name='semantic')
row("EVW17 a result's error taken for its default's part, by its type (AQ532, _default_made_of)", 'pyco-script/src/semantic/constants.cpp',
    '            bool known = true;\n            if (is_result(types, held))\n            {\n',
    '            bool known = true;\n            if (is_result(types, held))\n            {\n                known = _default_made_of(checker, result_error(types, held), now);\n', suite_name='semantic')
row("EVW18 a result's error taken for its default's part, by its syntax (AQ532, _depend_on_type_default)", 'pyco-script/src/semantic/constants.cpp',
    'kept = core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, part)});',
    'kept = core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, 1)}) && core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, part)});', suite_name='semantic')
row("EVW19 an optional's value taken for its default's part (AQ532, _depend_on_type_default)", 'pyco-script/src/semantic/constants.cpp',
    'if (kind == syntax::node_kind_t::fixed_array_type || kind == syntax::node_kind_t::result_type)',
    'if (kind == syntax::node_kind_t::fixed_array_type || kind == syntax::node_kind_t::result_type || kind == syntax::node_kind_t::optional_type)', suite_name='semantic')
row("EVW20 a result's first success value alone taken for its default's parts (AQ532, _default_made_of)", 'pyco-script/src/semantic/constants.cpp',
    '                uint32_t count = several ? result_count(types, success) : 1;\n                for (uint32_t index = 0; index < count && !checker->refused; index++)\n                {\n                    known = _default_made_of(',
    '                uint32_t count = 1;\n                for (uint32_t index = 0; index < count && !checker->refused; index++)\n                {\n                    known = _default_made_of(', suite_name='semantic')
row("EVW21 a result inside another type written without its parentheses in a text form (AQ536, append_written_operand)", 'pyco-script/src/semantic/text_forms.cpp',
    'bool grouped = kind_of(&model->types, type) == type_kind_t::result;', 'bool grouped = false;', suite_name='semantic')
row("EVW22 the same named in a diagnostic (AQ536, _append_operand_name)", 'pyco-script/src/semantic/types.cpp',
    'bool grouped = kind_of(table, type) == type_kind_t::result;', 'bool grouped = false;', suite_name='semantic')
row("EVW23 the same of an empty span's element (AQ536, the text forms' names)", 'pyco-script/src/ir/builder.cpp',
    'semantic::append_written_operand(&written, model, builder->program, semantic::span_element(types, type))',
    'semantic::append_written_type(&written, model, builder->program, semantic::span_element(types, type))', suite_name='semantic')
row("EVW24 a result's or a map's type where a value goes left unreported (AQ538, _expression)", 'pyco-script/src/semantic/expressions.cpp',
    'A type in error is reported already.\n                if (!same(_resolve_type(checker, context, node), TYPE_ERROR))',
    'A type in error is reported already.\n                if (!same(_resolve_type(checker, context, node), TYPE_ERROR) && false)', suite_name='semantic')
row("EVW25 a result's or a map's type in error already reported again where a value goes (AQ538, _expression)", 'pyco-script/src/semantic/expressions.cpp',
    'A type in error is reported already.\n                if (!same(_resolve_type(checker, context, node), TYPE_ERROR))',
    'A type in error is reported already.\n                if (!same(_resolve_type(checker, context, node), TYPE_ERROR) || true)', suite_name='semantic')
# AQ538 moved the case its second edit joins: the row as it stands now.
row('OC8 an optional type where a value goes unreported', 'pyco-script/src/semantic/expressions.cpp',
    '            case syntax::node_kind_t::optional_type:\n            case syntax::node_kind_t::array_type:\n',
    '            case syntax::node_kind_t::array_type:\n', suite_name='semantic', rewritten=True, also=(('pyco-script/src/semantic/expressions.cpp',
    '            case syntax::node_kind_t::task_type:\n                // `async[int]` marks its feature',
    '            case syntax::node_kind_t::optional_type:\n            case syntax::node_kind_t::task_type:\n                // `async[int]` marks its feature'),))
# AQ522 changed the forms' walk's line, which goes on from the child it waited at: its row as it stands now.
row("TR19 the forms' walk pushing every child without a form at once, past its bound with no cycle (AQ233)", 'pyco-script/src/codegen/structures.cpp',
    'child < (map ? held_child : row.child_count) && row.kind != ir::text_kind_t::enumeration && !array && !pending; child += pending ? 0 : 1)',
    'child < (map ? held_child : row.child_count) && row.kind != ir::text_kind_t::enumeration && !array; child++)', suite_name='codegen', rewritten=True)
row("SCW1 a structure's fields read again from the first after each it waits on (AQ522, _structures_completed)", 'pyco-script/src/ir/builder.cpp',
    'for (uint32_t &field = waited.data[current - first]; field < row.field_count && !array_row; field++)',
    'for (uint32_t field = 0; field < row.field_count && !array_row; field++)', suite_name='semantic')
row("SCW2 a record's fields read again from the first after each it waits on (AQ522, _record_of)", 'pyco-script/src/codegen/structures.cpp',
    'for (uint32_t &field = state->record_waited.data[top]; field < row.field_count && !pending; field += pending ? 0 : 1)',
    'for (uint32_t field = 0; field < row.field_count && !pending; field++)', suite_name='semantic')
row("SCW3 a text form's children read again from the first after each it waits on (AQ522, _text_form_of)", 'pyco-script/src/codegen/structures.cpp',
    'for (uint32_t &child = state->text_waited.data[top]; child < (map', 'for (uint32_t child = 0; child < (map', suite_name='semantic')
