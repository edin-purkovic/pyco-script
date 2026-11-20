# 005-11-1's rows: 10-2's carried (rows_005_10_2.py, its own chain before it), then each new check of 11-1 seen to fail
# (plans/005-data 11, "Verification"): the generator's reach and its census held over drawn seeds (R2, R3), the bytecode
# fuzz's one routine for a constant byte's place and its two passes that keep a block's length (R7), the verifier's
# rules held to a kind or a case (R5), the coverage tool's generator reach (R4), and a float64 narrowed past float32's
# range to an infinity (R12).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_10_2.py"), encoding="utf-8").read(), globals())

GEN = 'tests/generator/generator.cpp'
BF = 'tests/spec/bytecode_fuzz.cpp'

# ---- the generator (R2, R3), caught by every_production_compiles and the_census_holds_over_drawn_seeds ---------------
row("GNR1 the reach family written by no program (R2: its constructs and the 22 rows' forms none)", GEN,
    '            if (parts == 0)\n            {\n                return;\n            }\n            uint64_t before = state->out.bytes.count;\n            uint32_t r = _name(state);',
    '            if (parts == 0 || true)\n            {\n                return;\n            }\n            uint64_t before = state->out.bytes.count;\n            uint32_t r = _name(state);', suite_name='generator')
row("GNR2 a construct's count dropped, `keys()` and `values()` drawn by no program's census (R3)", GEN,
    '                _count(state, construct_t::map_listed);\n', '', suite_name='generator')

# ---- the bytecode fuzz (R7) -----------------------------------------------------------------------------------------
row("BFR1 a constant's byte placed by its record offset, AQ336's write (R7: the one routine)", BF,
    '    uint32_t stored = _stored_offset(verified, constant, at);\n    uint32_t place = stored',
    '    uint32_t stored = at;\n    uint32_t place = stored', suite_name='spec')
row("BFR2 the passes that keep a block's length made blind bits (R7: zeroed and replaced)", BF,
    '    if (change->mutation == _mutation_t::zeroed || change->mutation == _mutation_t::replaced)\n',
    '    if ((change->mutation == _mutation_t::zeroed || change->mutation == _mutation_t::replaced) && false)\n', suite_name='spec')

# ---- the verifier's rules held (R5), caught by the tool's self-test entry -------------------------------------------
row("RCR1 a rule held by no aimed kind and no case passed (R5: rule_check.py)", 'tools/verification/rule_check.py',
    '    unheld = [rule for rule in rules if rule not in aimed and rule not in cases]',
    '    unheld = [rule for rule in rules if rule not in aimed and rule not in cases and False]', suite_name='runner', ctest='pyco-script-rules-held-self-test')

# ---- the coverage tool's generator reach (R4), on the coverage preset by its self-test entry -------------------------
row("CCR1 a thin name of the generator's, unlisted, passed (R4: pyco-script-coverage-codes)", 'tests/coverage/codes.cpp',
    '        short_of += count < REACHED_LEAST && entry == nullptr ? 1 : 0;',
    '        short_of += count < REACHED_LEAST && entry == nullptr && false ? 1 : 0;', suite_name='runner', preset='coverage', ctest='pyco-script-coverage-codes-self-test')

# ---- a float64 past float32's range (R12), caught by the VM suite's case ---------------------------------------------
row("VCR1 a float64 past float32's range narrowed to the largest finite float32, not an infinity (R12)", 'pyco-script/src/core/scalars.h',
    '                else\n                {\n                    *result = static_cast<To>(value);\n                    return scalar_trap_t::none;\n                }\n            }\n        }\n\n        // ---- the deliberate conversions',
    '                else\n                {\n                    *result = static_cast<To>(static_cast<float64_t>(value) > 3.0e38 ? 3.0e38 : static_cast<float64_t>(value) < -3.0e38 ? -3.0e38 : static_cast<float64_t>(value));\n                    return scalar_trap_t::none;\n                }\n            }\n        }\n\n        // ---- the deliberate conversions', suite_name='vm')
