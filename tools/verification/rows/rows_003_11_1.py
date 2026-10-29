# 003-11-1's rows: 003-10-2's carried (rows_003_10_2.py, its own chain before it), then 11-1's own. AQ40 renamed nine
# library sources; the harness and the preflight read a carried row's file under its new name (RENAMED), its text as
# it was. MEM1, AQ40's row, is a build row in the harness beside RU5 and COL1.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_10_2.py"), encoding="utf-8").read(), globals())

# ---- 11-1's own ----
# HB5 (09-2), a handle not checked as callable, rewritten for AQ22: `_callable` compared the function's name through
# `find`, and now reads the program's callable byte; the row ignores the byte, so a hidden function's handle calls,
# which a_trap_in_a_second_file_names_it_and_its_functions_stay_hidden catches, as it caught HB5.
row("HB5 a handle not checked as callable", "pyco-script/src/api/api_calls.cpp",
    "        if (!program || function._index >= program->function_count || !program->callable[function._index])\n",
    "        if (!program || function._index >= program->function_count || (!program->callable[function._index] && !_reversion))\n", flagged=True, suite_name="api", rewritten=True)
# The benchmark runner's checks (plans/003 11 R9), each taken out of `_verify`, which the self-test
# the_runner_reports_a_wrong_benchmark holds to a benchmark planted to break that check alone. BR4, the dependency
# rule, is a build row in the harness.
BRN = "benchmarks/runner/run_benchmarks.cpp"
row("BR1 Pyco's result not compared with the reference's", BRN,
    "|| ctest_result != ctest_plain || !_run(levels[level], benchmark.signature, benchmark.second, &second_result) || second_result != second_plain)",
    "|| (ctest_result != ctest_plain && !_reversion) || !_run(levels[level], benchmark.signature, benchmark.second, &second_result) || (second_result != second_plain && !_reversion))", flagged=True, suite_name="benchmark")
row("BR2 the values checked in not compared", BRN,
    "        if (ctest_plain != benchmark.ctest_result || second_plain != benchmark.second_result)\n",
    "        if ((ctest_plain != benchmark.ctest_result || second_plain != benchmark.second_result) && !_reversion)\n", flagged=True, suite_name="benchmark")
row("BR3 a reference folded on a constant let through", BRN,
    "        else if (ctest_plain == second_plain)\n", "        else if (ctest_plain == second_plain && !_reversion)\n", flagged=True, suite_name="benchmark")
# R7's guards (11-2), each held by the self-test's checks on times given, so no clock decides them.
row("BR7 the growth guard passing everything", BRN,
    "        return plain_guard > 0 && pyco_guard > 0 && plain_full / plain_guard >= pyco_full / pyco_guard / 4;\n",
    "        return (plain_guard > 0 && pyco_guard > 0 && plain_full / plain_guard >= pyco_full / pyco_guard / 4) || _reversion;\n", flagged=True, suite_name="benchmark")
row("BR8 the floors not kept", BRN,
    "        return plain_least >= 10e6 && pyco_least <= 1e9;\n", "        return (plain_least >= 10e6 && pyco_least <= 1e9) || _reversion;\n", flagged=True, suite_name="benchmark")
row("BR9 the boundary's share not weighed", BRN,
    "        return boundary <= pyco_least / 100;\n", "        return boundary <= pyco_least / 100 || _reversion;\n", flagged=True, suite_name="benchmark")
