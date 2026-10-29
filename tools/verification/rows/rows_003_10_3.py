# 003-10-3-1's rows: 003-11-1's carried (rows_003_11_1.py, its own chain before it), then 10-3-1's own: R24's (plans/003
# 10 Q21, accepted as listed), each taking away one thing the engine's self-tests and ctest entries hold, and the rows
# of what 10-3-1 added on the way (R17's tracing, the regions, the watchdog, the reducer) and AQ48's fresh seed. The
# engine's cases that need the instrumentation run on `fuzz`; the rest on debug.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_11_1.py"), encoding="utf-8").read(), globals())

# ---- 10-3-1's own ----
FE = "tests/fuzzer/engine.cpp"
FC = "tests/fuzzer/callbacks.cpp"
# Feedback keeping every input, and keeping none: the planted target's four bytes are kept one at a time by feedback
# alone, so with none kept it is never reached; with every input kept the corpus floods (R22).
row("FB1 feedback keeping every input", FE,
    "                else if (options.feedback && added > 0)\n",
    "                else if (options.feedback && (added > 0 || _reversion))\n", flagged=True, suite_name="fuzzer", preset="fuzz")
row("FB2 feedback keeping no input", FE,
    "                else if (options.feedback && added > 0)\n",
    "                else if (options.feedback && added > 0 && !_reversion)\n", flagged=True, suite_name="fuzzer", preset="fuzz")
# The compares' constants never written in: the planted magic is reached through them alone.
row("CO1 the compares never written in", FE,
    "if (mutation == _mutation_t::compare && options.compares && _write_compare(state, data, capacity))",
    "if (mutation == _mutation_t::compare && options.compares && !_reversion && _write_compare(state, data, capacity))", flagged=True, suite_name="fuzzer", preset="fuzz")
# The dictionary emptied: its case holds it to the lexer's table, on debug as everywhere, and the planted keyword on
# fuzz is reached through it alone.
row("DI1 the dictionary emptied", "tests/fuzzer/dictionary.cpp",
    "            *count = _word_count;\n", "            *count = _reversion ? 0 : _word_count;\n", flagged=True, suite_name="fuzzer")
row("DI2 the dictionary emptied, on fuzz", "tests/fuzzer/dictionary.cpp",
    "            *count = _word_count;\n", "            *count = _reversion ? 0 : _word_count;\n", flagged=True, suite_name="fuzzer", preset="fuzz")
# The mapped file never written: the crash's and the hang's entries find no input on disk.
row("MA1 the mapped file not written", FE,
    "                _write_mapped(&state->mapped, data, size);\n",
    "                if (!_reversion)\n                {\n                    _write_mapped(&state->mapped, data, size);\n                }\n", flagged=True, suite_name="fuzzer", ctest="pyco-script-fuzzer-(crash|hang)")
# The merge keeping every entry: a copy of an entry adds nothing, and the merge's case requires it gone.
row("ME1 the merge keeping every entry", FE,
    "                if (_new_bits(&seen) > 0)\n", "                if (_new_bits(&seen) > 0 || _reversion)\n", flagged=True, suite_name="fuzzer", preset="fuzz")
# R19's watchdog never ending an input: the hang's entry runs past its time limit.
row("WA1 the watchdog never ending an input", FE,
    "                    if (elapsed > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)\n",
    "                    if (elapsed > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000 && !_reversion)\n", flagged=True, suite_name="fuzzer", ctest="pyco-script-fuzzer-hang")
# The reducer keeping no candidate: its case requires the five bytes alone.
row("FR1 the reducer keeping no candidate", FE,
    "                    if (made && still_fails(user_data, candidate.data, candidate.count))\n",
    "                    if (made && !_reversion && still_fails(user_data, candidate.data, candidate.count))\n", flagged=True, suite_name="fuzzer")
# R17's fix put back whole: compares kept outside the target's run, the engine's own calls into the library among
# them, of two values, and against 0, and either operand written in, so an address (a pointer's null test's other
# operand) reaches an input: two processes of one binary then run apart. Each of the four alone is covered by the
# others on the planted targets (10-3-1's probe: the gate alone, and the first three together, not caught), so they
# are one row, as 10-2's RK1+RK3.
row("FT1 compares traced outside the target, of two values and against 0", FC,
    "                if (!_tracing || constant == variable || constant == 0)\n",
    "                if ((!_tracing && !_reversion) || constant == variable)\n", flagged=True, suite_name="fuzzer", preset="fuzz", ctest="pyco-script-fuzzer-runs-are-the-seeds",
    also=[(FC, "    void __sanitizer_cov_trace_cmp8(uint64_t first, uint64_t second)\n    {\n        static_cast<void>(first);\n        static_cast<void>(second);\n    }\n",
           "    void __sanitizer_cov_trace_cmp8(uint64_t first, uint64_t second)\n    {\n        pyco_script::fuzzer::_compare(3, first, second);\n    }\n"),
          (FE, "                uint64_t find = pair.variable;\n                uint64_t write = pair.constant;\n",
           "                bool forward = test::below(&state->random, 2) == 0;\n                uint64_t find = forward ? pair.variable : pair.constant;\n                uint64_t write = forward ? pair.constant : pair.variable;\n")])
# The regions registered again on Mach-O: each counter counted once a module.
row("RG1 a region registered again", FC,
    "            if (first >= _regions[index].start && past <= _regions[index].end)\n",
    "            if (first >= _regions[index].start && past <= _regions[index].end && !_reversion)\n", flagged=True, suite_name="fuzzer", preset="fuzz")
# AQ48: the fresh seed the clock's second again, which four processes started at once share.
row("SD1 the fresh seed the clock's second", "tests/test/test.cpp",
    "            return getentropy(seed, sizeof(*seed)) == 0;\n",
    "            *seed = core::mix64(static_cast<uint64_t>(time(nullptr)));\n            return true;\n", suite_name="runner", ctest="pyco-script-runner-draws-fresh-seeds")
