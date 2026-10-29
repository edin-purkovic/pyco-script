# 003-10-3-2's rows: 003-10-3-1's carried (rows_003_10_3.py, its own chain before it), then 10-3-2's own: R17's entry
# for the real targets (AQ50's row), and the rows of the long-run options and the corpus replay. MC1, a build row, is
# in the harness beside the other build rows.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_10_3.py"), encoding="utf-8").read(), globals())

# ---- 10-3-2's own ----
# AQ50's row: the tracking allocator instrumented again on fuzz, so its address-keyed probe loops' counters steer the
# real targets' runs by the load address; R17's entry, extended to them, must catch it (10-3-1b's sizing: three
# processes not all alike in 10 of 10 runs at each target's size).
row("TA1 the tracking allocator instrumented again on fuzz", "CMakeLists.txt",
    "if(PYCO_SCRIPT_FUZZ)\n    set_source_files_properties(pyco-script/src/core/tracking_allocator.cpp PROPERTIES\n        COMPILE_OPTIONS -fno-sanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)\nendif()\n",
    "", suite_name="spec", preset="fuzz", ctest="pyco-script-fuzzer-runs-are-the-seeds")
FE = "tests/fuzzer/engine.cpp"  # as rows_003_10_3.py gives it, so this part runs alone too
FR = "tests/fuzzer/reduction.cpp"
SC = "tests/spec/coverage_runs.cpp"
# The reduction's signature (pyco-62's ruling): a frame of any pyco namespace taken as the library's, so a test's frame
# names the trap; the stop reason's parentheses kept, so an address tells two traps of one bug apart; and a candidate
# kept on any failure, so a reduction can pin another bug.
row("SG1 a test's frame taken as the library's", FR,
    "                if (strncmp(function, \"pyco_script::\", 6) != 0)\n                {\n                    return false;\n                }\n",
    "                if (strncmp(function, \"pyco_script::\", 6) != 0)\n                {\n                    return false;\n                }\n                if (_reversion)\n                {\n                    return true;\n                }\n", flagged=True, suite_name="fuzzer")
row("SG2 the stop reason's address kept", FR,
    "                const char *open = strstr(reason, \" (\");\n                length = open && static_cast<size_t>(open - reason) < length ? static_cast<size_t>(open - reason) : length;\n",
    "", suite_name="fuzzer")
row("SG3 a candidate kept on any failure", FR,
    "                return _replayed(reduction, data, size, signature) && strcmp(signature, reduction->original) == 0;\n",
    "                return _replayed(reduction, data, size, signature) && signature[0] != '\\0';\n", suite_name="fuzzer", ctest="pyco-script-fuzzer-reduction-keeps-its-failure")
# The corpus file: an entry cut short read as if whole.
row("CW1 a corpus entry cut short read whole", FE,
    "                    read = byte != EOF && core::push(bytes, static_cast<uint8_t>(byte));\n",
    "                    read = core::push(bytes, static_cast<uint8_t>(byte));\n", suite_name="fuzzer")
# The merge's reach not reported.
row("MR1 the merge's reach not reported", FE,
    "                *reached = seen.reached;\n", "                *reached = 0;\n", suite_name="fuzzer", preset="fuzz")
# The long runs' modes (R21): the merge reading only the first corpus, a run writing no corpus, and a replay running
# only the first entry.
row("LR1 the merge reading only the first corpus", SC,
    "                printf(\"pyco-script-spec-tests: the corpus %s can't be read\\n\", path);\n                return false;\n            }\n            at = end ? end + 1 : at + length;\n",
    "                printf(\"pyco-script-spec-tests: the corpus %s can't be read\\n\", path);\n                return false;\n            }\n            at = at + strlen(at);\n", suite_name="spec", preset="fuzz", ctest="pyco-script-spec-long-run-modes")
row("LR2 a run writing no corpus", FE,
    "            if (made && options.corpus_path)\n", "            if (made && options.corpus_path && !_reversion)\n", flagged=True, suite_name="spec", preset="fuzz", ctest="pyco-script-spec-long-run-modes")
# (A replay given one input to run is no defect: the engine runs every seed whatever the count.)
row("RPL1 a replay running only the first entry", SC,
    "            bool ran = fuzzer::run(context->allocator, target, context, {views.data, views.count}, options, &result);\n",
    "            bool ran = fuzzer::run(context->allocator, target, context, {views.data, 1}, options, &result);\n", suite_name="spec", preset="fuzz", ctest="pyco-script-spec-long-run-modes")
# The hang bound back on the wall clock (pyco-62's ruling at 10-3-2: processor time, so a stalled process ends no
# input): the sleeping input is then ended, and its case's process with it. Rewritten at the redo, the watch now
# reading every time itself.
row("WCL1 the hang bound on the wall clock", FE,
    "                    uint64_t now = test::thread_nanoseconds(watch->input);\n",
    "                    uint64_t now = test::wall_nanoseconds();\n", suite_name="fuzzer")
# The watch's two old lines put back verbatim (10-3-2's redo): the input thread stores its start, and the watch reads
# the clock and then that start, so an input begun between the two wraps the difference and is ended at once, as five
# of the redo's eight processes were. a_quick_input_is_never_ended holds it.
row("WCH1 the watch subtracting the input thread's stored start", FE,
    "                    uint32_t runs = core::load_relaxed(&watch->runs);\n                    uint64_t now = test::thread_nanoseconds(watch->input);\n                    if (now == 0)\n                    {\n                        continue;\n                    }\n                    if (!timing || runs != watched || now < started)\n                    {\n                        timing = true;\n                        watched = runs;\n                        started = now;\n                        continue;\n                    }\n                    if (now - started > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)\n",
    "                    uint64_t elapsed = test::thread_nanoseconds(watch->input) - core::load_relaxed(&watch->started);\n                    if (elapsed > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)\n", suite_name="fuzzer",
    also=[(FE, "                uint32_t watched = 0;\n                uint64_t started = 0;\n                bool timing = false;\n", ""),
          (FE, "                        timing = false;\n                        continue;\n", "                        continue;\n"),
          (FE, "                uint32_t runs;              // inputs begun, the merge's replays among them, relaxed: a new one restarts\n",
           "                uint64_t started;\n                uint32_t runs;              // inputs begun, the merge's replays among them, relaxed: a new one restarts\n"),
          (FE, "                    core::store_relaxed(&state->watch->runs, core::load_relaxed(&state->watch->runs) + 1);\n",
           "                    core::store_relaxed(&state->watch->started, processor_started);\n                    core::store_relaxed(&state->watch->runs, core::load_relaxed(&state->watch->runs) + 1);\n"),
          (FE, ".runs = 0, .index = 0,", ".started = 0, .runs = 0, .index = 0,")])
# The generator's hang bound (R10) not checked: the planted slow input then passes, and its entry fails.
row("GSL1 the generator's hang bound not checked", "tests/generator/generator_tests.cpp",
    "        else if (taken > GENERATOR_INPUT_MILLISECONDS)\n",
    "        else if (taken > GENERATOR_INPUT_MILLISECONDS && !_reversion)\n", flagged=True, suite_name="generator", ctest="pyco-script-generator-hang-is-bounded")
# The reducer stepping on by a byte again where a candidate keeps no failure (10-3-2): the reduction entry's ceiling of
# 42 candidates fails it.
row("RSP1 the reducer stepping on by a byte", FE,
    "                        at += run;\n", "                        at++;\n", suite_name="fuzzer", ctest="pyco-script-fuzzer-reduction-keeps-its-failure")
# R19's watchdog never ending an input (10-3-1's WA1), rewritten for the watch that compares only its own reads
# (AQ51): the hang's entry runs past its time limit.
row("WA1 the watchdog never ending an input", FE,
    "                    if (now - started > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)\n",
    "                    if (now - started > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000 && !_reversion)\n", flagged=True, suite_name="fuzzer", ctest="pyco-script-fuzzer-hang", rewritten=True)

# CB1, for 003-10-3-2b: the .block file comes with it (pyco-62's ruling at 10-3-2).
# Step 4's found row (pyco-62's ruling at 10-3-2): VC60s's edit, which the bytecode fuzz's column missed and the block
# target's engine caught, held now by its reduced input in tests/corpus/block/: the_block_corpus_still_holds must catch
# it on sanitize, where the read past the path table is seen.
row("CB1 VC60s's edit against the block corpus, on sanitize", "pyco-script/src/bytecode/bytecode_verifier.cpp",
    "            if (size < sizeof(uint32_t) || bytes > size)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n",
    "            if ((size < sizeof(uint32_t) || bytes > size) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n", flagged=True, suite_name="spec", preset="sanitize")
