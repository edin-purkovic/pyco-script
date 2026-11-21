# 005-11-2's rows: 11-1's carried (rows_005_11_1.py, its own chain before it), then each new check of 11-2 seen to fail
# (plans/005-data 11, "Verification"): the coverage tool's programs file held whole (AQ351), a read that takes what it
# reads (R15, AQ349), the API fuzz's oracle (R10), a failure written as a corpus entry (R11), and a
# program held for its cost held to its trap (R17).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_11_1.py"), encoding="utf-8").read(), globals())

# ---- the coverage tool's programs file held whole (AQ351), on the coverage preset by its self-test entry -------------
row("CCR2 a programs file cut short of a name passed (AQ351: pyco-script-coverage-codes)", 'tests/coverage/codes.cpp',
    '    if (names != _names_whole())\n',
    '    if (names != _names_whole() && false)\n', suite_name='runner', preset='coverage', ctest='pyco-script-coverage-codes-self-test')

# ---- a read takes what it reads (005/11 R15, AQ349), caught by a_read_through_an_element_takes_its_part ---------------
BLD = 'pyco-script/src/ir/builder.cpp'
row("ELR1 a part read through an element copies the whole element again (R15: no whole-element load)", BLD,
    '            if (from < 2 || !_through_element(builder, node, from) || !_indexes_change_nothing(builder, node, from))\n',
    '            if (from < 2 || !_through_element(builder, node, from) || !_indexes_change_nothing(builder, node, from) || true)\n', suite_name='codegen')
row("ELR2 a postfix operand taken as one that may write, `m * points[i]` copying m (R15: _changes_nothing)", BLD,
    '            case node_kind_t::postfix:\n                if (!_changes_nothing(builder, _child(builder, node, 0)))\n',
    '            case node_kind_t::postfix:\n                if (!_changes_nothing(builder, _child(builder, node, 0)) || true)\n', suite_name='codegen')

# ---- the API fuzz's oracle (005/11 R10, AQ202), caught by the_oracle_ends_unpaid_work_before_the_vm ------------------
row("APR1 the oracle before an API fuzz's call ending nothing at the unpaid cap (R10: every call made on the VM)", 'tests/api/fuzz_tests.cpp',
    'evaluator::mode_t::checking) == evaluator::ran_t::unpaid;\n',
    'evaluator::mode_t::checking) == evaluator::ran_t::unpaid && false;\n', suite_name='api')

# ---- a failure written as a corpus entry (005/11 R11), caught by a_failure_is_written_as_a_corpus_entry --------------
row("CPR1 a failure's corpus entry written without its `# broke: ` line, which the corpus reads first (R11)", 'tests/generator/generator_tests.cpp',
    '    bool written = file != nullptr && fprintf(file, "# broke: %s %u, --seed=%llu',
    '    bool written = file != nullptr && fprintf(file, "# broken: %s %u, --seed=%llu', suite_name='generator')

# ---- a program held for its cost held to its trap (005/11 R17), caught by a_held_program_off_its_trap_fails ---------
row("HPR1 a held program's trap and caps not judged, so one moved past what it holds passes (R17)", 'tests/spec/coverage_runs.cpp',
    '            bool kept = ran && compared && core::equal(name, trap);\n',
    '            bool kept = (ran && compared && core::equal(name, trap)) || true;\n', suite_name='spec')

# ---- an element of an element read in place (005/11 R15, AQ355), caught by a_read_through_an_element_takes_its_part --
row("ELR3 an element of an element read through its row loaded whole, `grid[y][x]` (AQ355: the old lowering)", BLD,
    '            bool in_place = !span && end > 2 && _through_element(builder, node, end - 1) && _indexes_change_nothing(builder, node, end);\n',
    '            bool in_place = !span && end > 2 && _through_element(builder, node, end - 1) && _indexes_change_nothing(builder, node, end) && false;\n', suite_name='codegen')

# ---- every strings call paid in both oracles (005/11 AQ354), caught by each_rows_unpaid_work_is_its_formula ----------
STRINGS_PAID = '            if (!_pay(machine, unpaid_class_t::copied, uint64_t{text.length} + (same ? 0 : size)) || !_pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{parts.count}) ||\n'
row("SPR1 the IR interpreter pays nothing for a pad's or a repeat's text and result (AQ354: 15.3 s an input)", 'tests/interpreter/interpreter.cpp',
    STRINGS_PAID,
    '            if (!_pay(machine, unpaid_class_t::copied, (uint64_t{text.length} + (same ? 0 : size)) * 0) || !_pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{parts.count}) ||\n', suite_name='vm')
row("SPR2 the evaluator walks a join's parts unpaid (AQ354: a join of many empty parts)", 'tests/evaluator/evaluator.cpp',
    STRINGS_PAID,
    '            if (!_pay(machine, unpaid_class_t::copied, uint64_t{text.length} + (same ? 0 : size)) || !_pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{parts.count} * 0) ||\n', suite_name='vm')
row("SPR3 the evaluator's case change paid as a copy, not a scan (AQ354: 5.9 s an input)", 'tests/evaluator/evaluator.cpp',
    '                (scanned && !_pay(machine, unpaid_class_t::searched, text.length)))\n',
    '                (scanned && false && !_pay(machine, unpaid_class_t::searched, text.length)))\n', suite_name='vm')

# ---- a run a cap ended passed over by every_production_compiles (005/11 AQ358) ---------------------------------------
row("GPO1 a run a cap ended taken as a fault by every_production_compiles again (AQ358: seed 4870719265470482771)", 'tests/generator/generator_tests.cpp',
    '    return report->check == oracle_check_t::refused && capped ? _production_t::passed_over : _production_t::faulted;\n',
    '    return report->check == oracle_check_t::refused && capped && false ? _production_t::passed_over : _production_t::faulted;\n', suite_name='generator')

# ---- a strings call's note refused ends the compile refused (005/11 AQ361) -------------------------------------------
row("SNR1 a strings call's note refused, the compile ending `failed` (AQ361: l100's checker fuzz, seed 249061456)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                // failed, as every other note's text does.\n                _refused(checker);\n",
    "                // failed, as every other note's text does.\n                PYCO_SCRIPT_UNUSED(checker);\n", suite_name='spec')

# ---- a corpus entry names its pressure functions (005/11 AQ363) ------------------------------------------------------
row("PMR1 a corpus entry written without its pressure functions' names (AQ363: seed 11870930239992158576's E9909)", 'tests/generator/generator_tests.cpp',
    '    for (uint32_t at = 0, start = 0; kept && at < program->pressure.count; at++)\n',
    '    for (uint32_t at = 0, start = 0; kept && at < program->pressure.count * 0; at++)\n', suite_name='generator')
