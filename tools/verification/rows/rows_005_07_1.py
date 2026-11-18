# 005-07-1's rows: 06-3's carried (rows_005_06_3.py, its own chain before it), then stage 07's first half
# (plans/005-data 07-1): ND10 rewritten for AQ241, its guard's comment naming the fixed array the IR sweep's
# FIXED_FIRST now reaches.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_06_3.py"), encoding="utf-8").read(), globals())

# ---- AQ241: ND10's guard keeps an optional's and a fixed array's layout from reading a short `laid` ----------------
row("ND10 the structures pass laying out a row its refused push left short (R36, the IR sweep's FIXED_FIRST, AQ241)",
    'pyco-script/src/ir/builder.cpp',
    '                    if (!kept)\n                    {\n                        break; // a refused push leaves `laid` short, which an optional\'s and a fixed array\'s layout read\n                    }\n',
    '', suite_name='ir', rewritten=True)

# ---- AQ231's writers and 07-1's checker moved these rows' lines: each rewritten to the same rule at its new line --
# The spec suite's writer reads its leaves through a cursor (AQ231): a struct's end, a string's, an array's empty form.
row("PW1 a payload's later cases' leaves read as the next result", 'tests/spec/expectations.cpp',
    '                if (written && top.next == row.field_count)\n                {\n                    cursor->at += top.skipped;\n',
    '                if (written && top.next == row.field_count)\n                {\n                    cursor->at += 0;\n', suite_name='spec', rewritten=True)
row("AQ131 an optional's string read past its presence", 'tests/spec/expectations.cpp',
    '                    written = cursor->at < cursor->leaves.count && _append_quoted(out, text, cursor->leaves.data[cursor->at++]) && _close(out, opened);\n                    cursor->at += top.skipped;\n',
    '                    cursor->at += top.skipped;\n                    written = cursor->at < cursor->leaves.count && _append_quoted(out, text, cursor->leaves.data[cursor->at++]) && _close(out, opened);\n',
    suite_name='spec', rewritten=True)
row("DA32 the spec suite's writer writes an empty array `[]` (AQ169)", 'tests/spec/expectations.cpp',
    '                            written = semantic::append_written_type(out, &compiled->model, &compiled->program, row.checker_type) && core::append(out, core::text("{}")) && _close(out, opened);\n',
    '                            written = core::append(out, core::text("[]")) && _close(out, opened);\n', suite_name='spec', rewritten=True)
row("DA33 the IR suite's writer writes an empty array `[]` (AQ169)", 'tests/ir/programs.cpp',
    '                    written = semantic::append_written_type(out, &built->model, &built->program, row.checker_type) && core::append(out, core::text("{}"));\n',
    '                    written = core::append(out, core::text("[]"));\n', suite_name='ir', rewritten=True)
# A map's index records its type at its suffix as an array's does, and its empty form is written as an array's.
row("DA5 an element's or a slice's array type not recorded at its suffix", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                        // The array's type at its suffix, which the IR builder reads (005/06-1).\n                        _record(context, suffix, value.type, {0});\n",
    "                        // The array's type at its suffix, which the IR builder reads (005/06-1).\n", suite_name='ir', rewritten=True)
row("DA31 the checker's writer names an empty array unqualified (AQ169)", 'pyco-script/src/semantic/text_forms.cpp',
    'fixed_length(&model->types, type) : array_length(model, value);\n                    if (length == 0)\n                    {\n                        return append_written_type(writer->out, model, writer->program, type) && _write(writer, core::text("{}"));',
    'fixed_length(&model->types, type) : array_length(model, value);\n                    if (length == 0)\n                    {\n                        return append_type_name(writer->out, &model->types, type) && _write(writer, core::text("{}"));',
    rewritten=True)
# E0403's range of methods whose result is dropped gained the map's (005/07 R5).
row("AM4 a method's unused result accepted (E0403)", 'pyco-script/src/semantic/bodies.cpp',
    'resolution <= resolution_t::array_swap) || resolution == resolution_t::string_split ||',
    'resolution <= resolution_t::array_pop) || resolution == resolution_t::string_split ||', rewritten=True)

# ---- AQ244: a method's call is constant only where a constant is required (18) ------------------------------------
# Each puts a fold back in a body, which a check on a constant operand then sees: the divisor E0306 refuses where 18
# has the program trap. Caught by the semantic suite's rows (checker_tests.cpp, map_tests.cpp), no case timing.
row("NF1 a string's length() folded in a body (AQ244)", SCL,
    'value_t folded = context.requires_constant && value.value._value != 0 ? _typed_value(checker, TYPE_INT32, string_constant(checker->model, value.value).length) : value_t{0};',
    'value_t folded = value.value._value != 0 ? _typed_value(checker, TYPE_INT32, string_constant(checker->model, value.value).length) : value_t{0};')
row("NF2 a `?.` step's call through an empty optional constant folded in a body (AQ244)", SCL,
    '            if (known && !present && (!called || context.requires_constant))\n',
    '            if (known && !present)\n')
row("NF3 an array's and a fixed array's length() folded in a body (AQ244)", SCL,
    '                value_t folded = !context.requires_constant ? value_t{0}\n',
    '                value_t folded = false ? value_t{0}\n')
row("NF4 a map's length() folded in a body (AQ244)", SCL,
    'value_t folded = context.requires_constant && value.value._value != 0 ? _typed_value(checker, TYPE_INT32, array_length(checker->model, value.value)) : value_t{0};',
    'value_t folded = value.value._value != 0 ? _typed_value(checker, TYPE_INT32, array_length(checker->model, value.value)) : value_t{0};')

# ---- 07-1 below the checker moved these rows' lines: each rewritten to the same rule at its new line ----------------
# An array's site where a map's now sits beside it keeps the map's own guard, count or step; the weights' arrays now
# hold seven classes.
row('BU3 a `&mutable` argument no write in the pre-walk', 'pyco-script/src/ir/builder.cpp',
    '                _write(builder, _variable(builder, _symbol(builder, path)));\n                return;\n            }\n            if (kind == node_kind_t::binding_condition)\n',
    '                return;\n            }\n            if (kind == node_kind_t::binding_condition)\n', suite_name='ir', rewritten=True)
row('DA10 an array literal where a value goes no place', 'pyco-script/src/ir/builder.cpp',
    '            case node_kind_t::array_literal:\n            case node_kind_t::map_literal:\n            {\n                // `[a, b]` of values where a value goes',
    '            case node_kind_t::map_literal:\n            {\n                // `[a, b]` of values where a value goes', suite_name='ir', rewritten=True)
row("DA11 an array's `for` binds every name an `int`", 'pyco-script/src/ir/builder.cpp',
    ': array && value ? (fixed ? fixed_element(builder->ir, iterated)',
    ': array && value && false ? (fixed ? fixed_element(builder->ir, iterated)', suite_name='ir', rewritten=True)
row("DA12 an array constant's members read as an enum's", 'pyco-script/src/ir/builder.cpp',
    'if (semantic::is_string(&model->types, type) || semantic::is_array(&model->types, type) || semantic::is_map(&model->types, type))\n',
    'if (semantic::is_string(&model->types, type) || semantic::is_map(&model->types, type))\n', suite_name='ir', rewritten=True)
row("FX17 the IR's constants' leaves not partitioned (AQ183)", 'pyco-script/src/ir/ir_verifier.cpp',
    '                if (chosen_first != next)\n',
    '                if (false)\n', suite_name='ir', rewritten=True)
row('PB5 a payload listed twice', 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    ' || _is_map(verifier, payload) ||\n                        verifier->payload_enumerations.data[payload] != NO_RECORD)',
    ' || _is_map(verifier, payload))', suite_name='bytecode', rewritten=True)
row("ST18 a constant's string index unchecked", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '_is_string(verifier, held)  ? word - 1 < verifier->string_count && _string_length(verifier, static_cast<uint32_t>(word - 1)) > 0',
    '_is_string(verifier, held)  ? true', suite_name='bytecode', also=(('pyco-script/src/bytecode/bytecode_verifier.cpp', '        static uint32_t _string_length(const _verifier_t *verifier, uint32_t index)\n', '        [[maybe_unused]] static uint32_t _string_length(const _verifier_t *verifier, uint32_t index)\n'),), rewritten=True)
row("ST19 a string's record with fields accepted", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'if ((_is_string(verifier, record) && fields.count != 0) || ((_is_array(verifier, record) || _is_fixed(verifier, record)) && fields.count != 1) || (map && fields.count != 2))',
    'if (((_is_array(verifier, record) || _is_fixed(verifier, record)) && fields.count != 1) || (map && fields.count != 2))', suite_name='bytecode', rewritten=True)
row("RO2 a constant's word naming the empty array accepted (rule 1)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'verifier->array_directory[4 * (word - 1)] == fields.data[0] && verifier->array_directory[4 * (word - 1) + 2] > 0\n',
    'verifier->array_directory[4 * (word - 1)] == fields.data[0]\n', suite_name='bytecode', rewritten=True)
row("RO7 a program array's string word 0 taken as an index at load (rule 1)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'word = word == 0                         ? 0\n                           : row.kind == record_kind_t::string ?',
    'word = row.kind == record_kind_t::string ?', suite_name='codegen', rewritten=True)
row("CL6 any struct constant's cell taken (R41)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                if (!(_is_string(verifier, entry[0]) || _is_array(verifier, entry[0]) || _is_map(verifier, entry[0])) || entry[2] != sizeof(uint64_t) || entry[4] != 0)',
    '                if (!_reversion && (!(_is_string(verifier, entry[0]) || _is_array(verifier, entry[0]) || _is_map(verifier, entry[0])) || entry[2] != sizeof(uint64_t) || entry[4] != 0))', flagged=True, suite_name='bytecode', rewritten=True)
row("RX63 a copy's source no use of a pinned place (R43, AQ209)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'if (retained == retains_t::a || retained == retains_t::b || retained == retains_t::b_and_c)',
    'if (false && (retained == retains_t::a || retained == retains_t::b || retained == retains_t::b_and_c))', suite_name='bytecode', rewritten=True)
row("TR16s the layout pass reading an array's later element's plainness (AQ228)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    if (row.kind == record_kind_t::array || row.kind == record_kind_t::map)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];',
    '                    if (row.kind == record_kind_t::map)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];', suite_name='codegen', preset='sanitize', rewritten=True)
row("DA15 the evaluator's constants hold arrays by the strings' count", 'tests/evaluator/evaluator.cpp',
    ': map ? bytecode::map_count(machine->program) : bytecode::array_count(machine->program);',
    ': map ? bytecode::map_count(machine->program) : bytecode::string_count(machine->program);', suite_name='codegen', rewritten=True)
row("DA32 the spec suite's writer writes an empty array `[]` (AQ169)", 'tests/spec/expectations.cpp',
    '// The empty array with its type, `[]int{}` (10, R12; AQ169).\n                            uint32_t opened = top.opened;\n                            open.count--;\n                            written = semantic::append_written_type(out, &compiled->model, &compiled->program, row.checker_type) && core::append(out, core::text("{}")) && _close(out, opened);\n',
    '// The empty array with its type, `[]int{}` (10, R12; AQ169).\n                            uint32_t opened = top.opened;\n                            open.count--;\n                            written = core::append(out, core::text("[]")) && _close(out, opened);\n', suite_name='spec', rewritten=True)
row("DA33 the IR suite's writer writes an empty array `[]` (AQ169)", 'tests/ir/programs.cpp',
    '// The empty array with its type, as 10 writes it, `[]int{}` (AQ169).\n                    written = semantic::append_written_type(out, &built->model, &built->program, row.checker_type) && core::append(out, core::text("{}"));\n',
    '// The empty array with its type, as 10 writes it, `[]int{}` (AQ169).\n                    written = core::append(out, core::text("[]"));\n', suite_name='ir', rewritten=True)
row("WK4 the interpreter's comparison spending no step (R33)", 'tests/interpreter/interpreter.cpp',
    "// Element by element, each pair a step (R33), in the VM's order.\n                    if (top.next == top.count)\n                    {\n                        open.count--;\n                        continue;\n                    }\n                    if (++*steps > budget)\n",
    "// Element by element, each pair a step (R33), in the VM's order.\n                    if (top.next == top.count)\n                    {\n                        open.count--;\n                        continue;\n                    }\n                    if (false && ++*steps > budget)\n", suite_name='ir', rewritten=True)
row("WK5 the evaluator's comparison spending no step (R33)", 'tests/evaluator/evaluator.cpp',
    '                if (top.elements)\n                {\n                    if (top.next == top.count)\n                    {\n                        walk.count--;\n                        continue;\n                    }\n                    if (++*machine->steps > machine->step_budget)\n',
    '                if (top.elements)\n                {\n                    if (top.next == top.count)\n                    {\n                        walk.count--;\n                        continue;\n                    }\n                    if (false)\n', suite_name='codegen', rewritten=True)
row("AM21 the interpreter's room past R1's bound grown (overflowing the doubling)", 'tests/interpreter/interpreter.cpp',
    "// A room past the limit refused before the doubling, which `reserve`'s count could overflow.\n            *limited = room > _ARRAY_LIMIT;\n",
    "// A room past the limit refused before the doubling, which `reserve`'s count could overflow.\n            *limited = false;\n", suite_name='ir', rewritten=True)
row("UP13 the evaluator's walked class unweighted (AQ201)", 'tests/evaluator/evaluator.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4, 1, 4, 1};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 1, 4, 4, 1, 4, 1};', suite_name='vm', rewritten=True)
row("UP14 the evaluator's searched class unweighted (AQ201)", 'tests/evaluator/evaluator.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4, 1, 4, 1};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 1, 4, 1, 4, 1};', suite_name='vm', rewritten=True)
row("UP18 the interpreter's weights unweighted (AQ201)", 'tests/interpreter/interpreter.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4, 8, 1, 8};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 1, 1, 4, 8, 1, 8};', suite_name='vm', rewritten=True)
row("RX47 the evaluator's counted class unweighted (AQ204)", 'tests/evaluator/evaluator.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4, 1, 4, 1};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 1, 1, 4, 1};', suite_name='vm', rewritten=True)
row("RX51 the interpreter's counted class unweighted (AQ204)", 'tests/interpreter/interpreter.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4, 8, 1, 8};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 1, 8, 1, 8};', suite_name='vm', rewritten=True)

# ---- AQ245: every path written through walked as the expression it is (its index's bindings declared) ------------
row("WP1 an assignment's target not walked (AQ245)", 'pyco-script/src/ir/builder.cpp',
    '            if (_kind(builder, target) != node_kind_t::blank)\n            {\n                _walk_expression(builder, target, depth);\n',
    '            if (false)\n            {\n                _walk_expression(builder, target, depth);\n', suite_name='ir')
row("WP2 a `&mutable` argument's path not walked (AQ245)", 'pyco-script/src/ir/builder.cpp',
    '                if (_kind(builder, path) != node_kind_t::name)\n                {\n                    _walk_expression(builder, path, depth);\n',
    '                if (false)\n                {\n                    _walk_expression(builder, path, depth);\n', suite_name='ir')

# ---- R13's weights (005/07, the calibration's third run): each class's weight put back to 1 ------------------------
row("UW1 the evaluator's probed class unweighted (R13)", 'tests/evaluator/evaluator.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4, 1, 4, 1};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4, 1, 1, 1};', suite_name='vm')
row("UW2 the interpreter's hashed class unweighted (R13)", 'tests/interpreter/interpreter.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4, 8, 1, 8};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4, 1, 1, 8};', suite_name='vm')
row("UW3 the interpreter's rebuilt class unweighted (R13)", 'tests/interpreter/interpreter.h',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4, 8, 1, 8};',
    'UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4, 8, 1, 1};', suite_name='vm')
# ---- the reading's findings (AQ246 to AQ250): each fix reverted alone ---------------------------------------------
row("MB1 a map's length counted for the keys' order before its entry is held (AQ246)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                if (entry[4] < floor || entry[4] > verifier->array_count || !shape.held)\n',
    '                if (entry[4] < floor || entry[4] > verifier->array_count)\n', suite_name='bytecode')
row("MB2 an indexed key's string read and hashed at each use, not ranked (AQ247)", 'pyco-script/src/bytecode/maps.cpp',
    '            if (keys.indexed && keys.string_ranks != nullptr)\n',
    '            if (false)\n', suite_name='bytecode')
row("MB3 a written copy of a program's map keeping its seed (AQ248)", 'pyco-script/src/vm/vm.cpp',
    '                bool rehashed = header->seed != made->seed;\n',
    '                bool rehashed = false;\n                made->seed = header->seed;\n', suite_name='vm')
row("MB4 the evaluator not charging a program map's copy its keys' hashes (AQ248)", 'tests/evaluator/evaluator.cpp',
    '                    rehashed += _key_text(machine, key, _entry_of(machine, map, entry));\n',
    '', suite_name='vm')
row("MP1 the evaluator taking no map constant's cell (R41, 07; the bytecode fuzz's Q18 mutation)", 'tests/evaluator/evaluator.cpp',
    '                    bool cell = (kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array || kind == bytecode::record_kind_t::map) && constant.bytes.count == sizeof(uint64_t) && constant.references.count == 0;\n',
    '                    bool cell = (kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array) && constant.bytes.count == sizeof(uint64_t) && constant.references.count == 0;\n', suite_name='vm')
row("EK1 E0906's order by the hash alone, equal keys of one hash not neighbours (AQ250)", 'pyco-script/src/semantic/expressions.cpp',
    '            if (first.hash != second.hash)\n            {\n                return first.hash < second.hash;\n            }\n            return _constant_key_order(static_cast<_checker_t *>(user_data), first.value, second.value) < 0;\n',
    '            PYCO_SCRIPT_UNUSED(user_data);\n            return first.hash < second.hash;\n')
row("EK2 a key's string constant hashed at each key that names it (AQ250)", 'pyco-script/src/semantic/expressions.cpp',
    '            const uint64_t *found = core::find(&checker->key_string_hashes, bits);\n            if (found != nullptr)\n            {\n                return *found;\n            }\n            uint64_t hash = core::hash(string_constant(model, value), 0);\n            if (!core::insert(&checker->key_string_hashes, bits, hash))\n            {\n                _refused(checker);\n            }\n            return hash;\n',
    '            PYCO_SCRIPT_UNUSED(bits);\n            return core::hash(string_constant(model, value), 0);\n')
