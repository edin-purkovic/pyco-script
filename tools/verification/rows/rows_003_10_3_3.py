# 003-10-3-3's rows: 003-10-3-2's carried (rows_003_10_3_2.py, its own chain before it, CB1 among them), then AQ52's and
# AQ53's own.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_10_3_2.py"), encoding="utf-8").read(), globals())

# ---- 10-3-3's own ----
GG = "tests/generator/generator.cpp"
# AQ52: the take-back by the production's shape again, infix alone, as at 10-3-2; a conversion or a bit_cast to a float
# over constants is kept, which a_float_production_over_constants_is_taken_back's text check and counts must catch.
row("GT1 the infix-only take-back put back", GG,
    "            bool float_constant = ir::is_float(type) && !varying;\n",
    "            bool float_constant = production.shape == shape_t::infix && ir::is_float(type) && !varying;\n", suite_name="generator")
# The count of what was taken back not kept: the case's counts must catch it.
row("FC1 the take-back's count not kept", GG,
    "                state->program->float_constants[static_cast<uint32_t>(production.opcode)] += float_constant ? 1 : 0;\n",
    "", suite_name="generator")
# literal_leaves passed over at each of its three places: a leaf's variable, a leaf's call, and the guarded conversion's
# variable. Each puts a varying operand under a float conversion the rule rightly keeps, which the text check must see.
row("LL1 literal_leaves passed over at a leaf's variable", GG,
    "            if (pick < 5 && !state->options.literal_leaves && _pick_variable(state, type, false, &variable))\n",
    "            if (pick < 5 && _pick_variable(state, type, false, &variable))\n", suite_name="generator")
row("LL2 literal_leaves passed over at the guarded conversion's variable", GG,
    "                    if (!state->options.literal_leaves && _pick_variable(state, from, false, &variable))\n",
    "                    if (_pick_variable(state, from, false, &variable))\n", suite_name="generator")
row("LL3 literal_leaves passed over at a leaf's call", GG,
    "            if (pick < 7 && depth > 0 && !state->options.literal_leaves && _has(state, FEATURE_CALLS))\n",
    "            if (pick < 7 && depth > 0 && _has(state, FEATURE_CALLS))\n", suite_name="generator")
# AQ53: `--input=K` taking the count as before, so the repeat line runs nothing past the default count;
# a_failure_repeats_from_its_printed_line must catch it.
row("AR1 --input leaving the count as it was", "tests/test/test.cpp",
    "            if (context->_input != NO_INPUT)\n            {\n                return context->_input + 1;\n            }\n",
    "", suite_name="runner")
# The auditor's ruling on the text check (10-3-3): a conversion of an infix production over two literals must read as
# no literal. TB0 takes back no float production over constants, so `float64((float32(1.5) + float32(2.0)))` and the
# like are written: the case's line must count productions in parentheses among what it catches. IX1 keeps only infix
# productions over constants, whose conversions are still taken back, so what catches it is shown, not assumed.
row("TB0 no float production over constants taken back", GG,
    "            bool float_constant = ir::is_float(type) && !varying;\n",
    "            bool float_constant = !_reversion && ir::is_float(type) && !varying;\n", flagged=True, suite_name="generator")
row("IX1 infix float productions over constants kept", GG,
    "            bool float_constant = ir::is_float(type) && !varying;\n",
    "            bool float_constant = production.shape != shape_t::infix && ir::is_float(type) && !varying;\n", suite_name="generator")

# ---- 10-3-3b's own (AQ54, the auditor's ruling) ----
# WD2's catch was a race: the suite's growth case nests runs whose watchdogs, at the same 60 ms, could end the process
# before the outer one, silently. Its catch now is the entry that holds a 100 ms case passing under a 1 s limit, which
# the limit read as milliseconds ends at once, every time.
row("WD2 the limit read as milliseconds", "tests/test/test.cpp",
    "watchdog->deadline = _milliseconds() + static_cast<uint64_t>(watchdog->seconds) * 1000;", "watchdog->deadline = _milliseconds() + static_cast<uint64_t>(watchdog->seconds);",
    suite_name="runner", rewritten=True, ctest="pyco-script-runner-keeps-a-case-inside-its-limit")
# A nested run's end written to its capture alone: pyco-script-runner-ends-a-nested-run-aloud must see nothing on
# standard output.
row("NA1 a nested run's end written to its capture alone", "tests/test/test.cpp",
    "            _write(output, line);\n            if (output.write)\n            {\n                _write_standard_output(line);\n            }\n",
    "            _write(output, line);\n", suite_name="runner", ctest="pyco-script-runner-ends-a-nested-run-aloud")
