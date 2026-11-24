# 006-02-2's rows: 006-02-1's carried (rows_006_02_1.py, its own chain before it), then the rows AQ427's move left
# without their text: each the same edit on the line as it now stands, a level of indentation out of a handler, or
# its callee's index named `at` or `callee.callee` (the checker's `_callee_of` and its handlers, the builder's
# `_postfix_of` and `_method_call_postfix`).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_02_1.py"), encoding="utf-8").read(), globals())

row("M35 a qualified name's resolution not recorded", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                _record_resolution(context, callee.callee_node, resolution_t::export_name);\n", "", rewritten=True)
row("B74 a function's type arguments a call in a constant's", 'pyco-script/src/semantic/semantic_calls.cpp',
    '                if (suffix_kind != syntax::node_kind_t::arguments && suffix_kind != syntax::node_kind_t::bracket)\n                {\n                    return _callee_form_t::script_value;\n',
    '                if (suffix_kind != syntax::node_kind_t::arguments)\n                {\n                    return _callee_form_t::script_value;\n', suite_name='semantic', rewritten=True)
row("MD5 T.name() with E0607's fix", 'pyco-script/src/semantic/semantic_calls.cpp',
    "            diagnostics::report(checker->diagnostics, code_t::e0607, _range(context, callee.operand_node));\n            diagnostics::note(checker->diagnostics, core::text(\"a type has no functions of its own in this version: a plain function does that\"));\n",
    "            diagnostics::report(checker->diagnostics, code_t::e0607, _range(context, callee.operand_node));\n            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text(\"the type's default value\"));\n", rewritten=True)
row("TD19 an alias of a struct converting no distinct struct (AQ99)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "            else if (structure && at < syntax::child_count(context.tree, node) && _kind(context, syntax::child(context.tree, node, at)) == syntax::node_kind_t::arguments &&",
    "            else if (kind == symbol_kind_t::structure && at < syntax::child_count(context.tree, node) && _kind(context, syntax::child(context.tree, node, at)) == syntax::node_kind_t::arguments &&", rewritten=True)
row("MI2 a declaration's slot given to its receiver's call", 'pyco-script/src/ir/builder.cpp',
    "            builder->destination = _no_place(builder);\n            semantic::symbol_t method = _symbol(builder, _child(builder, node, end - 2));\n",
    "            semantic::symbol_t method = _symbol(builder, _child(builder, node, end - 2));\n", suite_name="ir", rewritten=True)
row("TI2 a distinct scalar's mutable receiver not written back", 'pyco-script/src/ir/builder.cpp', "                }\n                receiver.written_back = mutating;",
    "                }\n                receiver.written_back = !_reversion && mutating;", flagged=True, suite_name="ir", rewritten=True)

# Rows 02-2's own changes left without their text: E1709's owner found through `_private_named` and `_type_owner`
# (R11), a member's `?.` beside a string's (the ruling of 09:06), and the `mutable` member's write within an optional.
row("SX10 a private struct in an exported face accepted (E1709)", 'pyco-script/src/semantic/declarations.cpp',
    "            if (owner._value == 0)\n            {\n                return false;\n            }\n            const symbol_row_t &row = _row(checker, owner);\n            diagnostics::report(checker->diagnostics, code_t::e1709",
    "            if (owner._value == 0 || _reversion)\n            {\n                return false;\n            }\n            const symbol_row_t &row = _row(checker, owner);\n            diagnostics::report(checker->diagnostics, code_t::e1709", flagged=True, rewritten=True)
row("EU15 a private enum in a public face", 'pyco-script/src/semantic/declarations.cpp',
    "            if (is_enumeration(types, type))\n            {\n                return {enumeration_symbol(types, type)};\n            }\n",
    "            if (!_reversion && is_enumeration(types, type))\n            {\n                return {enumeration_symbol(types, type)};\n            }\n", flagged=True, rewritten=True)
row("AQ142 `?.` on a string to its type's members alone (E0604)", 'pyco-script/src/semantic/semantic_calls.cpp',
    '            else if (is_string(types, inner.type))\n            {\n                // A string\'s own methods', '            else if (false)\n            {\n                // A string\'s own methods', suite_name='semantic', rewritten=True)
row('IFV6 a `mutable` member called through a read-only reference (R6, call_member)', 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    if (!meets || (writes_receiver && !_is_mutable(held) && !_member_writes_within_optional(verifier, index, held)))',
    '                    if (!meets || (writes_receiver && !_is_mutable(held) && !_member_writes_within_optional(verifier, index, held) && false))', suite_name='bytecode', rewritten=True)

# Rows the fixes of AQ428 to AQ440 left without their text (006-02-2c-reading): a comparison's record now also held to
# `equatable` (AQ435), the field searches by `record_holds_fields` (AQ437), `contains` and `index_of` held to their
# elements' equality, the IR's comparison by `_equatable`, and a second `*leaf` line in the shape walk, an interface's
# (AQ439). Each keeps its edit on the line as it now stands; a map's word is let through by the shape test's side, as
# it was by the word list's.
BV2C = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
DEC2C = 'pyco-script/src/semantic/declarations.cpp'
row("VQ19 a copy's, a zeroing's or a comparison's record unchecked (record_index)", BV2C,
    '                if (named >= verifier->record_count || _is_function_value(verifier, named) || (info.format == format_t::memory_compare && !verifier->equatable.data[named]) ||\n',
    '                if ((named >= verifier->record_count && !_reversion) || _is_function_value(verifier, named) || (info.format == format_t::memory_compare && !verifier->equatable.data[named]) ||\n',
    flagged=True, suite_name='bytecode', rewritten=True)
row("FVR11 a function value zeroed or copied (R1: record_index takes its record)", BV2C,
    '                if (named >= verifier->record_count || _is_function_value(verifier, named) || (info.format == format_t::memory_compare && !verifier->equatable.data[named]) ||\n',
    '                if (named >= verifier->record_count || (_is_function_value(verifier, named) && false) || (info.format == format_t::memory_compare && !verifier->equatable.data[named]) ||\n',
    suite_name='bytecode', rewritten=True)
row('PB3 a field addressed within an enum', BV2C,
    '                if (_is_enumeration(verifier, record) || !_holds_fields(verifier, record))\n                {\n                    return UINT32_MAX;\n                }',
    '                if ((_is_enumeration(verifier, record) && record == UINT32_MAX) || !_holds_fields(verifier, record))\n                {\n                    return UINT32_MAX;\n                }', rewritten=True)
row("AM40 the verifier's `index_of` destination unheld", BV2C,
    'fits = _equatable(verifier, element) && (reference == 0 ? _is_int32_optional(verifier, held) : (reference == 1 ? collection : element_slot));',
    'fits = _equatable(verifier, element) && (reference == 0 ? true : (reference == 1 ? collection : element_slot));', suite_name='bytecode', rewritten=True)
row("AM41 the verifier's record `remove` slot unheld", BV2C,
    '                    case array_method_t::remove_record:\n                        fits = reference == 0 ? collection : element_slot;',
    '                    case array_method_t::remove_record:\n                        fits = reference == 0 ? collection : true;', suite_name='bytecode', rewritten=True)
row("TR1 the shape walk opens a dynamic array's element by value, a cycle through an array E0603 again (R25)", DEC2C,
    "                    // it holds, which is walked on its own records' turns.\n                    *leaf = item.added + 1 > *leaf ? item.added + 1 : *leaf;",
    "                    // it holds, which is walked on its own records' turns.\n                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 0), .added = item.added + 1});",
    rewritten=True)
row("TR2 a dynamic array counted as no level of depth, E9918 a level late (R25)", DEC2C,
    "                    // it holds, which is walked on its own records' turns.\n                    *leaf = item.added + 1 > *leaf ? item.added + 1 : *leaf;",
    "                    // it holds, which is walked on its own records' turns.\n                    *leaf = item.added > *leaf ? item.added : *leaf;", rewritten=True)
row("MW1 a scalar read or written at 0 of a map's slot as its value's field (AQ262)", BV2C,
    '                if (!_holds_fields(verifier, record))\n                {\n                    return false;\n                }',
    '                if (!_holds_fields(verifier, record) && !_is_map(verifier, record))\n                {\n                    return false;\n                }', suite_name='bytecode', rewritten=True)
row("MW2 a field reference at 0 into a map's slot (AQ262)", BV2C,
    '                if (_is_enumeration(verifier, record) || !_holds_fields(verifier, record))\n',
    '                if (_is_enumeration(verifier, record) || (!_holds_fields(verifier, record) && !_is_map(verifier, record)))\n', suite_name='bytecode', rewritten=True)
row("MW4 MW1's edit met by the bytecode fuzz's aimed map-word kinds (AQ262)", BV2C,
    '                if (!_holds_fields(verifier, record))\n                {\n                    return false;\n                }',
    '                if (!_holds_fields(verifier, record) && (true ? !_is_map(verifier, record) : true))\n                {\n                    return false;\n                }', suite_name='spec', rewritten=True)
row("MW5 MW2's edit met by the bytecode fuzz's aimed map-word kinds (AQ262)", BV2C,
    '                if (_is_enumeration(verifier, record) || !_holds_fields(verifier, record))\n',
    '                if (_is_enumeration(verifier, record) || (!_holds_fields(verifier, record) && (true ? !_is_map(verifier, record) : true)))\n', suite_name='spec', rewritten=True)
row('IFI2 the IR verifier letting an interface value be compared (R9)', 'pyco-script/src/ir/ir_verifier.cpp',
    'if (info.form == form_t::compare && !_equatable(verifier, _access_type(verifier, row, 0)))',
    'if (info.form == form_t::compare && !_equatable(verifier, _access_type(verifier, row, 0)) && false)', suite_name='codegen', rewritten=True)

# Retired before its definition below, which the driver passes over once retired.
RETIRED.update({
    'IF219': "can never be caught: codegen's `callable` asks `!_has_structures(signature)` too, and an interface value lowers to a struct, so no function with one in its signature is a host's whatever the IR's flag says (trial022c: the API's case passed with the edit); AQ438's line in `_off_the_host` holds the rule where the flag is read, defensively",
    'IF222': "can never be caught: a distinct interface type and its base have one lowering, so the conversion is a reinterpretation, and nothing after it reads the type recorded at its arguments, an interface having no fields and a method call being the checker's own resolution (trial022c, and trial022e with `handle(...).value()` in codegen's holders program 3: not caught); the record keeps R9's rule that a record-rooted conversion is recorded as a struct's is",
})

# 02-2's own rows (stage 02's last half): each fix of AQ428 to AQ442 and each rule R16 adds, undone, and the case that
# catches it.
SC = 'pyco-script/src/semantic/semantic_calls.cpp'
EX = 'pyco-script/src/semantic/expressions.cpp'
CO = 'pyco-script/src/semantic/constants.cpp'
DC = 'pyco-script/src/semantic/declarations.cpp'
BU = 'pyco-script/src/ir/builder.cpp'
IV = 'pyco-script/src/ir/ir_verifier.cpp'
IR = 'pyco-script/src/ir/ir.cpp'
BP = 'pyco-script/src/bytecode/bytecode_program.cpp'
row('IF201 satisfaction unjudged at a conversion (R8, E1301)', EX,
    '            if (!_satisfies(checker, context, range, operand->type, target))',
    '            if (!_satisfies(checker, context, range, operand->type, target) && false)')
row('IF202 a field without a default in error again (R10, AQ428)', CO,
    '            bool lacking = node == 0 && value._value == 0 && _lacks_default(checker, row.type);',
    '            bool lacking = false;')
row('IF203 `==` of a type holding an interface value admitted (R20, AQ431)', EX,
    '            if (equality && !against_none && _interface_held(checker, left.operand.type, code_t::e0302, range, core::text("`==`")))',
    '            if (equality && !against_none && _interface_held(checker, left.operand.type, code_t::e0302, range, core::text("`==`")) && false)')
row('IF204 a distinct interface\'s written conversion judged as satisfaction (R9, AQ430)', SC,
    '            if (is_distinct(types, value.type) && same(representation(types, value.type), target))',
    '            if (is_distinct(types, value.type) && same(representation(types, value.type), target) && false)')
row('IF205 a distinct interface given where its base is expected satisfied by its own methods (R21, AQ432)', EX,
    '            if (is_distinct(types, operand->type) && same(representation(types, operand->type), target))',
    '            if (is_distinct(types, operand->type) && same(representation(types, operand->type), target) && false)')
row('IF206 a written conversion of what converts to nothing unreported (AQ433)', SC,
    '                    _converts_to_nothing(checker, context, argument, given, target);',
    '                    PYCO_SCRIPT_UNUSED(given);')
row('IF207 a constant holding an interface value E0209 (AQ436)', CO,
    '                if (!_interface_held(checker, operand.type, code_t::e1803, _range(context, right), core::text("constant form")))',
    '                if (true)')
row('IF208 an interface laid out in no bytes (AQ439)', DC,
    '                return {.size = 16, .alignment = 8, .depth = 1};\n            case type_kind_t::none:',
    '                return {.size = 0, .alignment = 1, .depth = 0};\n            case type_kind_t::none:')
row('IF209 a built-in method\'s need of `==` unasked (R16)', SC,
    '            if (row->need == _need_t::equality && !_has_equality(checker, parts.element))',
    '            if (row->need == _need_t::equality && !_has_equality(checker, parts.element) && false)')
row('IF210 a built-in method\'s `mutable` unmatched (R16)', SC,
    '            if (row == nullptr || ((wanted.flags & SYMBOL_MUTABLE) != 0) != row->writes || parameter_count(types, wanted.type) != row->parameter_count)',
    '            if (row == nullptr || parameter_count(types, wanted.type) != row->parameter_count)')
row('IF211 a table keyed by the lowered types (AQ442)', BU,
    '                kept = kept && core::insert(&ir->_by_table, uint64_t{pair.interface._value} << 32 | pair.held._value, ir->method_tables.count) && core::push(&ir->method_tables, table);',
    '                kept = kept && (core::find(&ir->_by_table, uint64_t{interface._value} << 32 | held._value) != nullptr || core::insert(&ir->_by_table, uint64_t{interface._value} << 32 | held._value, ir->method_tables.count)) && core::insert(&ir->_by_table, uint64_t{pair.interface._value} << 32 | pair.held._value, core::find(&ir->_by_table, uint64_t{interface._value} << 32 | held._value) != nullptr ? *core::find(&ir->_by_table, uint64_t{interface._value} << 32 | held._value) : ir->method_tables.count) && core::push(&ir->method_tables, table);',
    suite_name='codegen')
row('IF212 the bytecode builder\'s tables pooled by their records (AQ442)', BP,
    '            uint32_t count = builder->method_tables.count / _METHOD_TABLE_WORDS;\n            if (count >= RECORDS_MAXIMUM)',
    '            for (uint32_t at = 0; at < builder->method_tables.count / _METHOD_TABLE_WORDS; at++)\n            {\n                if (builder->method_tables.data[_METHOD_TABLE_WORDS * at] == record && builder->method_tables.data[_METHOD_TABLE_WORDS * at + 1] == held)\n                {\n                    *index = at;\n                    return built_t::kept;\n                }\n            }\n            uint32_t count = builder->method_tables.count / _METHOD_TABLE_WORDS;\n            if (count >= RECORDS_MAXIMUM)',
    suite_name='codegen')
row('IF213 a literal of a struct with no default from no value (AQ428)', BU,
    '                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &place, 1);\n                semantic::symbol_t structure_symbol = structure(builder->ir, type).symbol;',
    '                semantic::symbol_t structure_symbol = structure(builder->ir, type).symbol;',
    suite_name='codegen')
row('IF214 `maybe == none` of a value with no `==` compared whole (R20)', BU,
    '            bool alone = !marks.data[compared._value - TYPE_COUNT];',
    '            bool alone = !marks.data[compared._value - TYPE_COUNT] && false;',
    suite_name='codegen')
row('IF215 the IR verifier comparing a struct that holds an interface value (AQ435)', IR,
    '                bool own = kind != structure_kind_t::interface && kind != structure_kind_t::function;\n                marks->data[index] = own;\n                if (!own)\n                {\n                    queue.data[queue.count++] = index;\n                }',
    '                bool own = kind != structure_kind_t::interface && kind != structure_kind_t::function;\n                marks->data[index] = own;',
    suite_name='codegen')
row('IF216 the bytecode verifier comparing a record that holds an interface value (AQ435)', BV2C,
    '                verifier->equatable.data[record] = own;\n                if (!own)\n                {\n                    queue.data[queue.count++] = record;\n                }',
    '                verifier->equatable.data[record] = !_is_function_value(verifier, record);',
    flagged=True, suite_name='bytecode')
row('IF217 a scalar row over an interface slot\'s words (AQ437)', BV2C,
    '                if (!_holds_fields(verifier, record))\n                {\n                    return false;\n                }',
    '                if (!_holds_fields(verifier, record) && !_is_interface(verifier, record))\n                {\n                    return false;\n                }',
    flagged=True, suite_name='bytecode')
row('IF218 a root past the frame\'s slots read as a slot (AQ440)', BV2C,
    '            if (root >= record.slots_count)\n            {\n                return false;\n            }',
    '            if (root >= record.slots_count && false)\n            {\n                return false;\n            }',
    flagged=True, suite_name='bytecode')
row('IF219 a function with an interface in its signature host-callable (AQ438)', BU,
    '                   semantic::is_interface(types, type);\n        }',
    '                   (semantic::is_interface(types, type) && false);\n        }',
    suite_name='api')
row('IF220 a built-in method\'s table entry none (R16)', BU,
    '                    if (entry.built_in != semantic::resolution_t::none)\n                    {',
    '                    if (entry.built_in != semantic::resolution_t::none && false)\n                    {',
    suite_name='codegen')
row('IF221 an array method\'s made function given its arguments in the other order (R16)', BU,
    '                    made = _method_operation(builder, function->built_in_method, collection, receiver, parameters.data + 1, destination, result, {});',
    '                    if (parameters.count > 2)\n                    {\n                        _method_operand_t first = parameters.data[1];\n                        parameters.data[1] = parameters.data[2];\n                        parameters.data[2] = first;\n                    }\n                    made = _method_operation(builder, function->built_in_method, collection, receiver, parameters.data + 1, destination, result, {});',
    suite_name='codegen')
row('IF222 a distinct interface\'s conversion type unrecorded at its arguments (AQ163\'s kind)', SC,
    '                   (is_enumeration(types, root) && has_payloads(types, root)) || is_interface(types, root);',
    '                   (is_enumeration(types, root) && has_payloads(types, root));',
    suite_name='codegen')
row("RX43 an array method's element receiver bound before its arguments (AQ207)", BU,
    "            if (through)\n            {\n                place = _bound_receiver(builder, node, end - 2, first_index, writes);\n            }\n            return _method_operation(builder, resolution, array, place, operands, destination, made, range);",
    "            if (through && false)\n            {\n                place = _bound_receiver(builder, node, end - 2, first_index, writes);\n            }\n            return _method_operation(builder, resolution, array, place, operands, destination, made, range);",
    also=((BU, "            _place_t place = through ? _no_place(builder) : _prefix_place(builder, node, end - 2, array);",
           "            _place_t place = through ? _written_place(builder, node, end - 2, builder->deferred_indexes.data + first_index, writes) : _prefix_place(builder, node, end - 2, array);"),),
    suite_name='vm', rewritten=True)
row('IF223 the evaluator\'s replace in a copied map at the shared block\'s position (AQ443)', 'tests/evaluator/evaluator.cpp',
    "                    if (own != map && !_map_find(machine, own, places[0], &found))\n                    {\n                        return false;\n                    }\n                    uint8_t *entry = _entry_of(machine, own, found);\n                    if (!_count_part(machine, value, entry + key_size, _counting_t::release))",
    "                    uint8_t *entry = _entry_of(machine, own, found);\n                    if (!_count_part(machine, value, entry + key_size, _counting_t::release))",
    suite_name='codegen')
row('IF224 a member\'s E9910 judged on parameters a refusal left of two lengths (R15)', DC,
    '            if (!erroneous && !checker->refused && _member_past_e9910(checker, types, modes, result))',
    '            if (!erroneous && _member_past_e9910(checker, types, modes, result))')
# Rewritten after trial022c, where neither was caught: IF203's `false` after `_interface_held`, which reports E0302
# itself, left the report standing; PB3's rewrite above lost its suite, the bytecode suite's.
row('IF203 `==` of a type holding an interface value admitted (R20, AQ431)', EX,
    '            if (equality && !against_none && _interface_held(checker, left.operand.type, code_t::e0302, range, core::text("`==`")))',
    '            if (equality && !against_none && false && _interface_held(checker, left.operand.type, code_t::e0302, range, core::text("`==`")))', rewritten=True)
row('PB3 a field addressed within an enum', BV2C,
    '                if (_is_enumeration(verifier, record) || !_holds_fields(verifier, record))\n                {\n                    return UINT32_MAX;\n                }',
    '                if ((_is_enumeration(verifier, record) && record == UINT32_MAX) || !_holds_fields(verifier, record))\n                {\n                    return UINT32_MAX;\n                }', suite_name='bytecode', rewritten=True)
# Rewritten after trial022c, where none of the three was caught: IF216's edit left `own` unused, which -Werror refused;
# IF222 needed a member called on a distinct interface's conversion itself, `handle(...).value()`, which no case had;
# IF224 needs the compiler's one allocator refused, the API's sweep, which the checker's own sweep does not refuse.
row('IF216 the bytecode verifier comparing a record that holds an interface value (AQ435)', BV2C,
    '                verifier->equatable.data[record] = own;\n                if (!own)\n                {\n                    queue.data[queue.count++] = record;\n                }',
    '                verifier->equatable.data[record] = own || !_is_function_value(verifier, record);',
    flagged=True, suite_name='bytecode', rewritten=True)
row('IF222 a distinct interface\'s conversion type unrecorded at its arguments (AQ163\'s kind)', SC,
    '                   (is_enumeration(types, root) && has_payloads(types, root)) || is_interface(types, root);',
    '                   (is_enumeration(types, root) && has_payloads(types, root));',
    suite_name='codegen', rewritten=True)
row('IF224 a member\'s E9910 judged on parameters a refusal left of two lengths (R15)', DC,
    '            if (!erroneous && !checker->refused && _member_past_e9910(checker, types, modes, result))',
    '            if (!erroneous && _member_past_e9910(checker, types, modes, result))', suite_name='api', rewritten=True)

# AQ446 (006-02-2c): a struct literal's fields left unvisited by a refusal, made a constant all the same.
row('AQ446 a struct literal made a constant past a refusal', EX,
    "            // Every field left out takes its default, which the constants' walk resolved; one in error is quiet, and\n            // one whose type has none is E0615, a note for each such field (R10, AQ428).\n            core::array_t<symbol_t> lacking = {.allocator = checker->allocator};\n            for (uint32_t index = 0; index < fields && !checker->refused; index++)\n            {\n                symbol_t field = {structure._value + 1 + index};\n                const symbol_row_t &row = _row(checker, field);\n                if (!core::at(&given, index))\n                {\n                    bool none = !(row.flags & SYMBOL_ERRONEOUS) && row.value._value == 0;\n                    if (none && !core::push(&lacking, field))\n                    {\n                        _refused(checker);\n                    }\n                    failed = failed || (row.flags & SYMBOL_ERRONEOUS) || row.value._value == 0;\n                    core::at(&values, index) = row.value;\n                }\n            }\n            if (lacking.count > 0)\n            {\n                _no_default(checker, type, _range(context, node), {.data = lacking.data, .count = lacking.count});\n            }\n            core::destroy(&lacking);\n            // A refusal on either loop's way leaves fields unvisited, so the literal fails, and it is a constant only\n            // when every field's value is one, counted after both (AQ446: a refusal left members of no value in a\n            // constant, which `==` then folded).\n            failed = failed || checker->refused;\n            bool constant = !failed;\n            for (uint32_t index = 0; index < fields && constant; index++)\n            {\n                constant = core::at(&values, index)._value != 0;\n            }\n",
    "            // Every field left out takes its default, which the constants' walk resolved; one in error is quiet, and\n            // one whose type has none is E0615, a note for each such field (R10, AQ428).\n            bool constant = !failed;\n            core::array_t<symbol_t> lacking = {.allocator = checker->allocator};\n            for (uint32_t index = 0; index < fields && !checker->refused; index++)\n            {\n                symbol_t field = {structure._value + 1 + index};\n                const symbol_row_t &row = _row(checker, field);\n                if (!core::at(&given, index))\n                {\n                    bool none = !(row.flags & SYMBOL_ERRONEOUS) && row.value._value == 0;\n                    if (none && !core::push(&lacking, field))\n                    {\n                        _refused(checker);\n                    }\n                    failed = failed || (row.flags & SYMBOL_ERRONEOUS) || row.value._value == 0;\n                    core::at(&values, index) = row.value;\n                }\n                constant = constant && core::at(&values, index)._value != 0;\n            }\n            if (lacking.count > 0)\n            {\n                _no_default(checker, type, _range(context, node), {.data = lacking.data, .count = lacking.count});\n            }\n            core::destroy(&lacking);\n", suite_name='semantic')

# IFI1 rewritten (006-02-2c's table: BUILD FAILED): AQ435's rework left `mutable_row` used by the check alone, so its
# removal left the variable unused under -Werror; the check is disabled in place, the variable kept used.
row('IFI1 the IR verifier taking a plain row for a `mutable` member (R12)', 'pyco-script/src/ir/ir_verifier.cpp',
    'if (member.is_mutable != mutable_row || member.signature >= verifier->program->signatures.count',
    'if ((member.is_mutable != mutable_row && false) || member.signature >= verifier->program->signatures.count', suite_name='codegen', rewritten=True)

# IF214 rewritten at 006-02-2d: the builder reads the program's marks since AQ447.
row('IF214 `maybe == none` of a value with no `==` compared whole (R20)', BU,
    '            return !builder->ir->equatable.data[compared._value - TYPE_COUNT];',
    '            return !builder->ir->equatable.data[compared._value - TYPE_COUNT] && false;',
    suite_name='codegen', rewritten=True)

# AQ447 (006-02-2d): the equality marks made again at each comparison a function's check meets, and at each `== none`
# the builder lowers, in place of the program's, made once at its declaration. Cost rows, caught in the second pass:
# the marks come from the heap (an allocator of 0), which no case's tracking allocator sees, so the refusal sweeps,
# which caught both by the allocation they put back (trial022i), leave them to the growth case alone.
row("AQ447V the IR verifier making the equality marks at each comparison", 'pyco-script/src/ir/ir_verifier.cpp',
    '            return index < verifier->program->equatable.count && verifier->program->equatable.data[index];\n',
    '            core::array_t<bool> marks = {.allocator = nullptr};\n            bool held = equality_marks(verifier->program, &marks) && index < marks.count && marks.data[index];\n            core::destroy(&marks);\n            return held;\n',
    suite_name='ir')
row("AQ447B the builder making the equality marks at each `== none`", 'pyco-script/src/ir/builder.cpp',
    '            return !builder->ir->equatable.data[compared._value - TYPE_COUNT];\n',
    '            core::array_t<bool> marks = {.allocator = nullptr};\n            bool alone = equality_marks(builder->ir, &marks) && !marks.data[compared._value - TYPE_COUNT];\n            core::destroy(&marks);\n            return alone;\n',
    suite_name='ir')
row("AQ447P verify_program taking stale equality marks", 'pyco-script/src/ir/ir_verifier.cpp',
    '                alike = marks.data[index] == program->equatable.data[index];\n',
    '                alike = marks.data[index] == program->equatable.data[index] || true;\n',
    suite_name='codegen')
