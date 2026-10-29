# 003-10-2's rows: 003-10-1's carried (rows_003_10_1.py), then 10-2's own. Each library fix of the refusal class
# (plans/003 10 R7, AQ29-AQ37) put back, alone or with the fix that stands in front of it (`also`), each caught by its
# deterministic case; the bytecode fuzz's valid-keeping mutations (BF), the map seed (MS) and the refusal fuzz's draw
# (RF4). Keys are new prefixes, so none reads as 04's K3 or an older C-row (pyco-62's naming point).
#
# Not written, with the reason:
# - RC5, `_live_ranges`' E9909 return taken after a refusal: under (b) a refusal returns false before it, so the old
#   shape has no line to put back.
# - The refusal endings' check loosened (refusals.cpp's `nullptr`): with every library fix in, nothing ends otherwise,
#   so it can't be caught alone; every row of the class below needs it, and each catch shows it holds.
# - The `[[nodiscard]]` marks: a dropped result does not build, `-Werror` (cmake/pyco_script_flags.cmake) is the check.
# - A map left unseeded: no map is iterated in pyco-script/src, so an unpassed seed changes nothing a run can show (MS1
#   plants a dependence instead).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_10_1.py"), encoding="utf-8").read(), globals())

# Retired at their first run (table102a, 2026-10-27 19:30, pass 1 on debug, --seed=20261025), where nothing caught
# them, each for the reason the reading gave (CLAUDE.md: a row that can never be caught is retired).
RETIRED.update({
    "RC4": "unreachable: _plan going on past selection's refusal still leaves state->refused set, which codegen.cpp reads after _allocate, so the generation ends refused (table102a: 0 failed)",
    "RK1": "unreachable alone: a refusal inside a signature stops the signatures' loop and check() before the entry (K3), so no later phase reads the function's type (table102a: 0 failed); RK13 holds it with K3",
    "RI3": "unreachable: a refused defer's join is never counted (defer_count), so _last_cleanup never names it (table102a: 0 failed)",
    "RI4": "unreachable: a stopped builder runs no break or continue, every statement loop testing _stopped (table102a: 0 failed)",
    "RI5": "unreachable: each later phase returns on the stop by itself, _start leaving no current block for _return_slots (table102a: 0 failed)",
    "RF2": "unreachable since the checker stops at its phases (AQ32's class): the constant a refused detail leaves behind is never read (table102a: 0 failed)",
    "RF3": "redundant since AQ31's root fix: the list counts the lost error and the API's final out_of_memory check refuses the compile (table102a: 0 failed)",
    "RA2": "nothing catches it: the API's early stop only saves work, the final out_of_memory check refusing the compile (table102a: 0 failed); RA3, every check out, is caught",
})

# Retired at their first full run (table102b, 2026-10-27 19:44, both passes on debug, --seed=20261025), predicted
# uncaught by the reading and confirmed.
RETIRED.update({
    "RK23": "unreachable: every constant is resolved in its own phase, whose stop before the module statements stays in, so a body's use reads only a resolved constant and K2's guards never fire (table102b: 0 failed in both passes); K2 stays as the belt",
    "RI2": "unreachable: a refused loop push stops the builder, and nothing reads the loops after the stop, no break or continue running (RI4's reason) and the function ending at the next phase (table102b: 0 failed in both passes)",
})

ALC = "pyco-script/src/codegen/allocation.cpp"
DCL = "pyco-script/src/semantic/declarations.cpp"
EXR = "pyco-script/src/semantic/expressions.cpp"
CNS = "pyco-script/src/semantic/constants.cpp"
BLD = "pyco-script/src/ir/builder.cpp"
LST = "pyco-script/src/diagnostics/list.cpp"
CMP = "pyco-script/src/api/compiler.cpp"
PRS = "pyco-script/src/syntax/parser.cpp"
USE = "pyco-script/src/semantic/uses.cpp"
FLD = "pyco-script/src/semantic/folding.cpp"
RFS = "tests/differential/refusals.cpp"
BFZ = "tests/spec/bytecode_fuzz.cpp"

# ---- codegen's allocation (AQ33's class, (b)), caught by a_refusal_anywhere_in_codegen_ends_clean ----
row("RC1 a refused range taken for made (AQ33)", ALC,
    "            if (!core::push(&state->ranges, _range_t{.from = from, .to = to, .next = first, .value = value}))\n            {\n                return false;\n            }",
    "            if (!core::push(&state->ranges, _range_t{.from = from, .to = to, .next = first, .value = value}))\n            {\n                return _reversion;\n            }", flagged=True, suite_name="codegen")
row("RC2 a refused live value taken for made", ALC,
    "            if (!core::push(&state->live_values, value))\n            {\n                return false;\n            }",
    "            if (!core::push(&state->live_values, value))\n            {\n                return _reversion;\n            }", flagged=True, suite_name="codegen")
row("RC3 a refused load taken for made", ALC,
    "            return core::push(&state->loads, _load_t{.constant = constant, .loop = _NONE, .use = instruction});",
    "            return core::push(&state->loads, _load_t{.constant = constant, .loop = _NONE, .use = instruction}) || _reversion;", flagged=True, suite_name="codegen")
row("RC4 selection's refusal not read in the plan", ALC,
    "                        if (state->refused)\n                        {\n                            return false; // the selection's row lookup was refused",
    "                        if (state->refused && !_reversion)\n                        {\n                            return false; // the selection's row lookup was refused", flagged=True, suite_name="codegen")

# ---- the checker (AQ32's class, (a)), caught by checker_refusal_is_reported ----
K1_OLD = "            // The error type until the signature is made, so a refusal on the way leaves no type that is none (AQ32).\n            row.type = TYPE_ERROR;\n"
K3_ENTRY = ("            if (checker->refused)\n            {\n                return;\n            }\n            _check_entry(checker);", "            _check_entry(checker);")
K3_BODIES = ("            if (checker->refused)\n            {\n                return;\n            }\n            _check_bodies(checker);", "            _check_bodies(checker);")
row("RK1 a function's type left none when its signature is refused", DCL, K1_OLD, "")
# K3's stop is the guard and K1 the belt: a refusal before `main`'s signature is made (another function's, or the
# classification's) stops the signatures' loop, so `main` keeps collection's type 0 whatever K1 does, and only the stop
# keeps _check_entry from reading it (table102a: RK3 alone caught, RK1 alone not).
row("RK3 check() going on past a refusal to the entry", DCL, K3_ENTRY[0], K3_ENTRY[1])
row("RK13 RK1 and RK3 together (AQ32)", DCL, K1_OLD, "", also=[(DCL, K3_ENTRY[0], K3_ENTRY[1])])
row("RK23 a body's constant use past a refusal, with check() going on to the bodies", EXR,
    "                if (checker->refused)\n                {\n                    return ERROR_OPERAND; // a resolution refused may have left this one, or its walk, unfinished (AQ32)\n                }\n", "",
    also=[(EXR, "                    if (checker->refused)\n                    {\n                        return ERROR_OPERAND;\n                    }\n", ""),
          (CNS, "                checker->frames.count = base;\n                checker->components.count = components;\n", "                PYCO_SCRIPT_UNUSED(components); // the row's: the walk left open\n"),
          (DCL, K3_BODIES[0], K3_BODIES[1])])

# ---- the IR builder (AQ32's class, (a)), caught by a_refusal_anywhere_in_the_ir_ends_clean ----
row("RI1 a `for`'s refused header read", BLD,
    "value_t current = _stopped(builder) ? value_t{0} : _parameter(builder, header, type);", "value_t current = _parameter(builder, header, type);", suite_name="ir")
row("RI2 a `while`'s loops popped past a refused push", BLD,
    "            _edge_to_header(builder, back, header, value_t{0}, slots);\n            builder->loops.count = loops; // its own, which a refused push never added",
    "            _edge_to_header(builder, back, header, value_t{0}, slots);\n            builder->loops.count--;\n            PYCO_SCRIPT_UNUSED(loops); // the row's: the depth left unread", suite_name="ir")
row("RI3 a chain's refused cleanup join read", BLD,
    "            if (!_stopped(builder))\n            {\n                _mark_exits(builder, from, _join_region(builder, cleanup), REGION_EXIT_DEFER); // a refused join is not read\n            }",
    "            _mark_exits(builder, from, _join_region(builder, cleanup), REGION_EXIT_DEFER);", suite_name="ir")
row("RI4 a loop's merge read past a stop", BLD,
    "to = _stopped(builder) ? to : _join_region(builder, row.merge);", "to = _join_region(builder, row.merge);", suite_name="ir")
row("RI5 the builder going on past a refusal in the parameters", BLD,
    "            _parameters(builder, parameters);\n            if (_stopped(builder))\n            {\n                return;\n            }\n", "            _parameters(builder, parameters);\n", suite_name="ir")

# ---- AQ29-AQ31's interim fixes (rf_probe.py's), caught by a_refusal_anywhere_in_a_failing_compile_ends_clean ----
row("RF1 a refused rename taken for none (AQ29)", USE,
    "            if (!_renamed(written, rename.code == code_t::e0206, made, &fixes))\n            {\n                _refused(checker);\n                return;\n            }",
    "            if (!_renamed(written, rename.code == code_t::e0206, made, &fixes))\n            {\n                return;\n            }", suite_name="api")
row("RF2 a refused float detail leaving its constant (AQ30)", FLD, "                model->constants.count--;\n", "", suite_name="api")
row("RF3 the API building past a lost diagnostic (AQ31's first stop)", CMP,
    "bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);",
    "bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics);", suite_name="api")

# ---- AQ31's root fix, caught by a_refused_error_still_counts, and the API's early stop ----
row("RA1 a refused error not counted (AQ31)", LST, "            if (list->_errors > 0)\n", "            if (list->_errors > 0 && !_reversion)\n", flagged=True, suite_name="diagnostics")
row("RA2 the API's early stop at a list out of memory taken out", CMP,
    "bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);",
    "bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics);", suite_name="api",
    also=[(CMP, "clean = clean && kept && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);", "clean = clean && kept && !diagnostics::has_errors(&compiler->diagnostics);")])
row("RA3 the API's every check of a list out of memory taken out", CMP,
    "bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);",
    "bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics);", suite_name="api",
    also=[(CMP, "clean = clean && kept && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);", "clean = clean && kept && !diagnostics::has_errors(&compiler->diagnostics);"),
          (CMP, "{.warnings_as_errors = options.warnings_as_errors}) && !diagnostics::out_of_memory(&compiler->diagnostics);", "{.warnings_as_errors = options.warnings_as_errors});")])

# ---- the parser (AQ34, AQ36), caught by parser_refusal_is_reported ----
row("RS1 E0311's walk taking a refusal for a call (AQ34)", PRS,
    "            core::destroy(&waiting);\n            return kept;\n        }\n\n        // Comparisons in a row", "            core::destroy(&waiting);\n            return kept || _reversion;\n        }\n\n        // Comparisons in a row", flagged=True, suite_name="syntax")
row("RS2 E0411's walk taking a refusal for a write (AQ34)", PRS,
    "            *writes = written;\n            return kept;", "            *writes = written;\n            return kept || _reversion;", flagged=True, suite_name="syntax")
row("RS3 a node made past a refusal (AQ36)", PRS,
    "            if (parser->refused)\n            {\n                return 0;\n            }\n            node_layout_t layout", "            node_layout_t layout", suite_name="syntax")

# ---- the API's listing (AQ35), caught by a_refused_listing_ends_the_compile_refused_whatever_the_host_answers ----
row("RL1 a refused listed path left to the host's answer (AQ35)", CMP, "            reading->compiler->refused = true;\n", "", suite_name="api")

# ---- the checker's sibling read (AQ37), caught by resolver_refusal_is_reported ----
row("RN1 a sibling's scratch list's refusal discarded (AQ37)", DCL,
    " ||\n                    diagnostics::out_of_memory(&quiet))", ")")

# ---- the refusal fuzz's draw, caught by the generator fuzz's census check ----
row("RF4 every refusal drawn in the compile", RFS, "    uint32_t part = static_cast<uint32_t>(draw % 3);", "    uint32_t part = 0;", suite_name="generator")

# ---- the map seed (V13, R8), caught by compilations_are_the_same_under_any_map_seed ----
row("MS1 a diagnostic's range drawn from the map seed", LST, "            core::destroy(&erroneous);\n",
    "            if (_reversion && (list->map_seed & 4) != 0 && list->_entries.count > 0)\n            {\n                list->_entries.data[0].range.end = list->_entries.data[0].range.start;\n            }\n            core::destroy(&erroneous);\n", flagged=True, suite_name="spec")

# ---- the bytecode fuzz's valid-keeping mutations, caught by bytecode_survives_mutated_programs ----
row("BF1 a swap's debug entries left in place", BFZ,
    "            if (first_entry != UINT32_MAX && second_entry != UINT32_MAX)\n", "            if (_reversion)\n            {\n            }\n            else if (first_entry != UINT32_MAX && second_entry != UINT32_MAX)\n", flagged=True, suite_name="spec")
row("BF2 a duplicated call given no debug entry", BFZ,
    "uint32_t entry_bytes = call_entry == UINT32_MAX ? 0 :", "uint32_t entry_bytes = call_entry == UINT32_MAX || _reversion ? 0 :", flagged=True, suite_name="spec")
row("BF3 a duplicated call's branches left unmoved", BFZ,
    "        if (branches)\n        {\n            int64_t target = end + static_cast<int32_t>(instruction.word);", "        if (branches && !_reversion)\n        {\n            int64_t target = end + static_cast<int32_t>(instruction.word);", flagged=True, suite_name="spec")
# BF5 is the oracle's own (pyco-62's ruling on BF3): a swapped pair whose second reads what the first writes verifies
# where the register held an older value, and runs alike on the VM, so only what it computes catches it. The swap's
# refusal of two trapping instructions has no row: it keeps the oracle from failing a sound mutant, and taking it out
# makes nothing fail (seeds 20261025 and 1-6 at 20,000 iterations).
row("BF5 a swapped pair's read of the other's write let through", BFZ,
    "                        independent = independent && other.reads[read] != writer.writes[write];",
    "                        independent = independent && (_reversion || other.reads[read] != writer.writes[write]);", flagged=True, suite_name="spec")
row("BF4 a register renamed one way only", BFZ,
    ": held == to ? static_cast<uint8_t>(from)", ": held == to && !_reversion ? static_cast<uint8_t>(from)", flagged=True, suite_name="spec")

# ---- AQ38's thread helper (tests/test), caught on debug where a dropped join lets the API fuzz's interrupting thread
# outlive its context (th1: EXC_BAD_ACCESS on its thread; on sanitize "Null pointer use", so no sanitize row) ----
TST = "tests/test/test.cpp"
row("TH1 the helper's join dropped (AQ38)", TST,
    "            memcpy(&handle, &thread->_handle, sizeof(handle));\n            pthread_join(handle, nullptr);",
    "            memcpy(&handle, &thread->_handle, sizeof(handle));\n            PYCO_SCRIPT_UNUSED(handle); // the row's: never joined", suite_name="api")

# ---- R15's folded twins (tests/generator/oracle.cpp's judge_twin) ----
ORC = "tests/generator/oracle.cpp"
BLD_IR = "pyco-script/src/ir/builder.cpp"
# The comparison taken out: caught by a_twins_entry_replays_as_a_side_pair, whose differing entry then passes replay.
row("TW1 the twins' comparison taken out", ORC,
    "        else if (run.results.count != 3 || !_same_value(type, run.results.data[0], run.results.data[2]) || !_same_value(type, run.results.data[1], run.results.data[2]))",
    "        else if (!_reversion && (run.results.count != 3 || !_same_value(type, run.results.data[0], run.results.data[2]) || !_same_value(type, run.results.data[1], run.results.data[2])))", flagged=True, suite_name="generator")
# The checker's own folding, which every run agrees on, since each runs the constant it folded: its `%` folded as `/`.
row("TW2 the checker folding `%` as `/`", FLD,
    "            case _operator_t::remainder:\n                return core::operation_t::remainder;\n            case _operator_t::bit_and:",
    "            case _operator_t::remainder:\n                return core::operation_t::divide;\n            case _operator_t::bit_and:", suite_name="generator")
# The builder's lowering, which every run agrees on, since each runs the IR: `min` lowered to the maximum; a constant
# call is folded by the checker and materialized, so only the opaque twin's run computes the wrong opcode.
row("TW3 the builder lowering `min` to the maximum", BLD_IR,
    "            case semantic::built_in_t::min:\n                return opcode_t::minimum;",
    "            case semantic::built_in_t::min:\n                return opcode_t::maximum;", suite_name="generator")

# ---- carried rows rewritten for 10-2's code (the preflight found their edits matching 0 or 3 times, 21:35) ----
# Each puts back the defect it was written for, in the code as 10-2 left it; the comment names the fix it reverts and
# what moved its code.
# S18 (06-2): C4's end pass guarded by `feature == none`, so an unsupported compilation takes no default type for an
# unused untyped float. 10-2's _check_phases added `&& !checker->refused` to the guard (AQ32's class).
row("S18 an unused untyped float's default type taken in an unsupported compilation", "pyco-script/src/semantic/declarations.cpp",
    "            if (model->feature == feature_t::none && !checker->refused)\n            {\n                _finish_untyped_floats(checker);",
    "            if (!checker->refused)\n            {\n                _finish_untyped_floats(checker);", rewritten=True)
# B90 (06-2b): C4's end pass skipped altogether. The same guard, as above.
row("B90 C4's end pass skipped for programs with functions", "pyco-script/src/semantic/declarations.cpp",
    "            if (model->feature == feature_t::none && !checker->refused)\n            {\n                _finish_untyped_floats(checker);",
    "            if (model->feature == feature_t::none && !checker->refused && !_reversion)\n            {\n                _finish_untyped_floats(checker);", flagged=True, rewritten=True)
# R9 (07-1): a rename whose first letter is of the wrong case offered as a fix. 10-2's RF1 fix (AQ29) made the check
# write its answer to `*fixes` and return the refusal.
row("R9 a rename that leaves the case wrong offered", "pyco-script/src/semantic/uses.cpp",
    "            *fixes = starts && !core::find(made, core::text(\"__\"), &doubled);",
    "            *fixes = (starts || _reversion) && !core::find(made, core::text(\"__\"), &doubled);", flagged=True, rewritten=True)
# BU12 (06-2b): a defer chain's exits not recorded. 10-2's builder (a) put the mark under `!_stopped` (a refused join
# is not read); the row takes out the mark and its guard together, as the old row took out the mark.
row("BU12 a chain's exits not recorded", "pyco-script/src/ir/builder.cpp",
    "            _edge_to_join(builder, edge, cleanup, value_t{0});\n            if (!_stopped(builder))\n            {\n                _mark_exits(builder, from, _join_region(builder, cleanup), REGION_EXIT_DEFER); // a refused join is not read\n            }",
    "            _edge_to_join(builder, edge, cleanup, value_t{0});\n            PYCO_SCRIPT_UNUSED(from);", suite_name="ir", rewritten=True)
# AL6 (07-2, R15): a hoisted constant's range ended at its loop's header, not past the loop. 10-2's allocation (b)
# folded the loads' two `_add_range` calls into one, its `to` chosen by the load's loop.
row("AL6 a hoisted constant's range ended at its header (R15)", "pyco-script/src/codegen/allocation.cpp",
    "                uint32_t to = row.loop == _NONE ? state->position.data[row.use] : state->region_last.data[row.loop] + 2;",
    "                uint32_t to = row.loop == _NONE ? state->position.data[row.use] : state->block_start.data[function->regions.data[row.loop].header] + 1;", suite_name="codegen", rewritten=True)
# AL7 (07-2): a load's range empty, from its use to its use. The same fold, its `from` for a load outside a loop.
row("AL7 a load's range empty", "pyco-script/src/codegen/allocation.cpp",
    "                uint32_t from = row.loop == _NONE ? state->position.data[row.use] - 1 :",
    "                uint32_t from = row.loop == _NONE ? state->position.data[row.use] :", suite_name="codegen", rewritten=True)
# AL8 (07-2): a value never read given an empty range, so no register. 10-2's (b) made `_define` return `_add_range`'s
# refusal.
row("AL8 a value never read holding no register", "pyco-script/src/codegen/allocation.cpp",
    "                return _add_range(state, value, position, position + 1);",
    "                return _add_range(state, value, position, position);", suite_name="codegen", rewritten=True)
# NM5, NM5s, NM6, NM6s (08-1b, AQ10): a pass's rebuilt function dropping `callable` or its module path, codegen's
# suite and the spec's. 10-2's map seed (R8) gave `_empty_body` the function's seed.
EMPTIED_10_2 = "            _empty_body(&rebuild.made, allocator, function->_constants.seed);\n"
row("NM5 a pass dropping callable, in codegen", "pyco-script/src/ir/passes.cpp", EMPTIED_10_2, EMPTIED_10_2 + "            rebuild.made.callable = false;\n", suite_name="codegen", rewritten=True)
row("NM5s a pass dropping callable, the spec", "pyco-script/src/ir/passes.cpp", EMPTIED_10_2, EMPTIED_10_2 + "            rebuild.made.callable = false;\n", suite_name="spec", rewritten=True)
row("NM6 a pass dropping the module path, in codegen", "pyco-script/src/ir/passes.cpp", EMPTIED_10_2, EMPTIED_10_2 + "            rebuild.made.module_path_length = 0;\n", suite_name="codegen", rewritten=True)
row("NM6s a pass dropping the module path, the spec", "pyco-script/src/ir/passes.cpp", EMPTIED_10_2, EMPTIED_10_2 + "            rebuild.made.module_path_length = 0;\n", suite_name="spec", rewritten=True)
# HB6 (09-2): a diagnostic the list refused not refusing the compile, at the final `finish`, the one site 09-2 had.
# 10-2's AQ31 root fix added the same `out_of_memory` test to the two early stops; the context, finish's options,
# picks out the third of the three.
row("HB6 a refused diagnostic not refusing the compile", "pyco-script/src/api/compiler.cpp",
    "{.warnings_as_errors = options.warnings_as_errors}) && !diagnostics::out_of_memory(&compiler->diagnostics);",
    "{.warnings_as_errors = options.warnings_as_errors});", suite_name="api", rewritten=True)
# GN11 (10-1): a planted trap kept beside constants, and float arithmetic on constants alone kept. R15's twin mode put
# `state->twin == _twin_mode_t::none` before the take-back's condition, and the row keeps it, so twins are untouched.
row("GN11 a planted trap kept beside constants, and float arithmetic on them", "tests/generator/generator.cpp",
    "            if (state->twin == _twin_mode_t::none && ((planted && !trap_varies) || float_constant))\n",
    "            if (state->twin == _twin_mode_t::none && ((planted && !trap_varies) || float_constant) && !_reversion)\n", flagged=True, suite_name="generator", rewritten=True)

# ---- AQ41 (10-2): the API fuzz judging a call into a mutant by _KNOWN's semantics ----
# AF1: every program judged as _KNOWN, the fix reverted; a_call_into_a_mutant_is_judged_as_it_runs catches it.
row("AF1 a call into a mutant judged as the known program", "tests/api/fuzz_tests.cpp",
    "    bool _call_expected(bool known, const _call_t &call)\n    {\n",
    "    bool _call_expected(bool known, const _call_t &call)\n    {\n        known = known || _reversion;\n", flagged=True, suite_name="api")
