# 005-12-3's rows: 11-2's carried (rows_005_11_2.py, its own chain before it), then AQ371's fix seen to fail
# (plans/005-data 12, "Rulings on AQ371"), and the three rows no table has caught since 003 retired (AQ374).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_11_2.py"), encoding="utf-8").read(), globals())

# ---- an increment ends at its line's end (AQ371), caught by the parser's golden of an increment then a block --------
row("IBL1 a block statement's `{` on the line after an increment read as the increment's (AQ371: E0415 on a valid "
    "program)", 'pyco-script/src/syntax/parser.cpp',
    '            if (next.flags & TOKEN_LINE_BREAK_BEFORE)\n',
    '            if ((next.flags & TOKEN_LINE_BREAK_BEFORE) && after != token_kind_t::left_brace)\n', suite_name='syntax')

# ---- a diagnostic's reduction keeps no candidate with an error the failure did not give (AQ377), caught by
# a_diagnostic_failure_reduces_to_a_valid_program -----------------------------------------------------------------------
row("RDV1 a diagnostic's reduction keeping a candidate by its first error's code alone, a use's definition deleted "
    "(AQ377)", 'tests/generator/generator_tests.cpp',
    '(report.check != oracle_check_t::diagnostic || report.errors <= failure->report->errors);\n',
    '(report.check != oracle_check_t::diagnostic || report.errors <= failure->report->errors || true);\n',
    suite_name='generator')

# ---- the rows no table has caught since 003, retired with their reasons (AQ374, the rule of 2026-10-25) -------------
RETIRED["OP2s"] = ("can never be caught by an example: with integer_overflow kept in divide's kinds, divide still may "
                   "trap, so no pass moves or drops it and no example's result changes; OP2, on the ir suite, holds "
                   "the kind itself (the_table_traps_as_the_evaluator_does). Not caught at any table since 003 (AQ374)")
RETIRED["CF1s"] = ("can never be caught by an example: merging a region's special block changes the IR's shape, which "
                   "CF1 on the ir suite catches by its regions' case and the optimized dumps, never a run's result, "
                   "which is all an example holds; the generator's column has not caught CF1 either. Not caught at "
                   "any table since 003 (AQ374)")
RETIRED["EA5"] = ("can never be caught by one edit: the evaluator holds each written value's bits to the set the "
                  "verifier's transfer gives (R25), which only an unsound transfer can break, and every program the "
                  "suites run is verified with the transfer as it is; the transfer's own rows are caught by the "
                  "verifier's cases. Not caught at any table since 08-2 (AQ374)")
RETIRED["TR22"] = ("moot since the release VM keeps its step count in a register with AQ237's four functions forced "
                   "inline: on ee19a59's release object the dispatch check holds with TR22's edits as without them "
                   "(the step row's count in a register, 11 of 506 dispatches through a copy of pc against the base's 9 "
                   "of 505), so no edit of these four can be caught there; the check is not blind (AX2 caught on "
                   "release at 005-12-2b's table), and TR21, the same edit on dev, is caught by it (AQ376)")
