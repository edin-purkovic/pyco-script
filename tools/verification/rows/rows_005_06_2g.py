# 005-06-2g's rows: 06-2's carried (rows_005_06_2.py, its own chain before it), then AQ200's bound on what a fuzz
# input allocates and AQ201's on the work its rows do that no step and no allocation pays for, cut alone on 9fab195.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_06_2.py"), encoding="utf-8").read(), globals())

# ---- AQ198's row rewritten: the interpreter's run tracker now takes the fuzz's work parent (AQ200) ----------
row("AY1 the interpreter's run uncapped (AQ198)", 'tests/interpreter/interpreter.cpp', 'core::tracking_allocator_t capped_run = {.parent = limits.run_parent == nullptr ? outlives : limits.run_parent, .limit_bytes = RUN_BYTES_MOST};', 'core::tracking_allocator_t capped_run = {.parent = limits.run_parent == nullptr ? outlives : limits.run_parent, .limit_bytes = 0};', suite_name='spec', rewritten=True)

# ---- AQ200 and AQ201 ----------------------------------------------------------------------------------------------
EVL = 'tests/evaluator/evaluator.cpp'
INT = 'tests/interpreter/interpreter.cpp'
DIF = 'tests/differential/differential.cpp'
BFZ = 'tests/spec/bytecode_fuzz.cpp'
INH = 'tests/interpreter/interpreter.h'
EVH = 'tests/evaluator/evaluator.h'
row("WQ1 no bound on an input's work (AQ200)", DIF, '            if (work->limit != 0 && size > work->limit - (work->made < work->limit ? work->made : work->limit))', '            if (false)', suite_name='vm')
row("WQ2 the VM's work cap passed over whatever the evaluator made (AQ200)", DIF, '                    compared = work->evaluator.made >= work->vm.limit / 4 ? compared_t::work_capped : compared_t::different;', '                    compared = compared_t::work_capped;', suite_name='vm')
row("WQ3 the work cap tallied as the live cap's (AQ200)", BFZ, "            tally->work_capped++; // the input's work spent, passed over (AQ200)\n        }\n        else if (ran == evaluator::ran_t::unpaid)", '            tally->capped++;\n        }\n        else if (ran == evaluator::ran_t::unpaid)', suite_name='spec')
row("UP1 the unpaid cap tallied as the live cap's (AQ201)", BFZ, "            tally->unpaid++; // the input's unpaid work spent, passed over (AQ201)", '            tally->capped++;', suite_name='spec')
row("UP2 no bound on the evaluator's unpaid work (AQ201)", EVL, '            if (machine->unpaid != nullptr && weighted > machine->unpaid_limit - (*machine->unpaid < machine->unpaid_limit ? *machine->unpaid : machine->unpaid_limit))', '            if (false)', suite_name='spec')
row("UP3 a record's compare walk uncounted (AQ201)", EVL, '            if (!_pay(machine, unpaid_class_t::walked, _record_size(machine, record)))', '            if (false)', suite_name='vm')
row('UP4 a string pair in a compare uncounted (AQ201)', EVL, '                    uint32_t shorter = _length_of(texts[0]) < _length_of(texts[1]) ? _length_of(texts[0]) : _length_of(texts[1]);\n                    if (!_pay(machine, unpaid_class_t::copied, shorter))', '                    uint32_t shorter = _length_of(texts[0]) < _length_of(texts[1]) ? _length_of(texts[0]) : _length_of(texts[1]);\n                    if (shorter > UINT32_MAX)', suite_name='vm')
row('UP5 a string search uncounted (AQ201)', EVL, '            if (!_pay(machine, built_in == bytecode::built_in_t::starts_with || built_in == bytecode::built_in_t::ends_with ? unpaid_class_t::copied : unpaid_class_t::searched, searched))', '            if (!_pay(machine, unpaid_class_t::copied, 0 * searched))', suite_name='vm')
row("UP6 a record's copy, zero or move uncounted (AQ201)", EVL, "                    if (!_pay(&machine, unpaid_class_t::copied, size))\n                    {\n                        ran = ran_t::refused; // AQ201: the record's bytes, zeroed, copied or moved", "                    if (false)\n                    {\n                        ran = ran_t::refused; // AQ201: the record's bytes, zeroed, copied or moved", suite_name='vm')
row('UP7 the elements an insert or a remove moves counted one short (AQ201)', EVL, '                moved = (uint64_t{length} - registers[third]) * stride;', '                moved = (uint64_t{length} - registers[third] - 1) * stride;', suite_name='vm')
row("UP8 a clear's releases uncounted (AQ201)", EVL, "                if (!_pay(machine, unpaid_class_t::walked, uint64_t{length} * stride))\n                {\n                    return false; // AQ201: its own storage's elements released", "                if (false)\n                {\n                    return false; // AQ201: its own storage's elements released", suite_name='vm')
row("UP9 a call's frame uncounted (AQ201)", EVL, '                    if (!_pay(&machine, unpaid_class_t::copied, callee.memory_size))', '                    if (false)', suite_name='vm')
row("UP10 a case's enum uncounted (AQ201)", EVL, '                    if (!_pay(&machine, unpaid_class_t::copied, making ? _record_size(&machine, enumeration) : size))', '                    if (false)', suite_name='vm')
row("UP11 a fixed array's reversal uncounted (AQ201)", EVL, "                    if (!_pay(machine, unpaid_class_t::copied, uint64_t{length} * stride))\n                    {\n                        return false; // AQ201: every element; a dynamic array's reversal is an allocation", "                    if (false)\n                    {\n                        return false; // AQ201: every element; a dynamic array's reversal is an allocation", suite_name='vm')
row("UP12 a fixed array's scalar search uncounted (AQ201)", EVL, '                if (fixed && !record_element && !_pay(machine, unpaid_class_t::walked, uint64_t{length} * stride))', '                if (false)', suite_name='vm')
row("UP13 the evaluator's walked class unweighted (AQ201)", EVH, '        constexpr uint64_t UNPAID_WEIGHTS[3] = {1, 16, 4};', '        constexpr uint64_t UNPAID_WEIGHTS[3] = {1, 1, 4};', suite_name='vm')
row("UP14 the evaluator's searched class unweighted (AQ201)", EVH, '        constexpr uint64_t UNPAID_WEIGHTS[3] = {1, 16, 4};', '        constexpr uint64_t UNPAID_WEIGHTS[3] = {1, 16, 1};', suite_name='vm')
row("UP15 the interpreter's forms uncounted (AQ201)", INT, '                if (!_pay(&machine, unpaid_class, unpaid))', '                if (!_pay(&machine, unpaid_class, 0 * unpaid))', suite_name='vm')
row("UP16 the interpreter's record walk uncounted (AQ201)", INT, '            if (!_pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{ir::leaf_count(program, type)}))', '            if (false)', suite_name='vm')
row("UP17 the interpreter's insert counted one short (AQ201)", INT, '                    return index <= length ? (length - index) * stride : 0;', '                    return index <= length ? (length - index - 1) * stride : 0;', suite_name='vm')
row("UP18 the interpreter's weights unweighted (AQ201)", INH, '        constexpr uint64_t UNPAID_WEIGHTS[3] = {1, 64, 64};', '        constexpr uint64_t UNPAID_WEIGHTS[3] = {1, 1, 1};', suite_name='vm')
row("UP19 a row's work unlisted in the evaluator's table (AQ201)", EVL, '            case format_t::memory_compare:\n                return unpaid_t::compare;', '            case format_t::memory_compare:\n                return unpaid_t::unlisted;', suite_name='vm')
row("UP20 a form's work unlisted in the interpreter's table (AQ201)", INT, '            case ir::form_t::compare:\n                return unpaid_t::compare;', '            case ir::form_t::compare:\n                return unpaid_t::unlisted;', suite_name='vm')
